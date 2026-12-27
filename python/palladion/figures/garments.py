"""A figure's own clothes as cloth: which of its faces they are, what they are sewn to, and what they meet.

A garment is a mesh of the figure's, or some faces of the one skin that the whole figure is. It keeps its node and its look; what the rig makes of
it goes on unseen beside it, and the cloth hangs from that where it lies close to the body and is free where it doesn't. All is found where the
figure stands at rest, for that is how its clothes were made to fit."""

from __future__ import annotations

import contextlib
import hashlib
from dataclasses import dataclass, replace

import numpy as np

from palladion.three_d.even import Onto, edges_of, even, finer, laid_flat, nearest_on, pieces, sewn_up, stands_over

from . import forms, record
from .files import UNDER as BODY
from .files import _finer, mesh_data
from .skins import Mesh

#: How far from the body a garment at rest is held by it, and from where on it is free, in metres.
CLOSE, FREE = .008, .03
#: How far its lining may lie from a garment's outside.
THICK = .025
#: How far over a garment what holds it reaches; how high over the cloth, or deep under it, what is drawn of it may stand; and how thick that is.
ROPE, HIGH, SHEET = .18, .025, .003
#: How steeply it may rise there from one point to the next.
STEEP = 1.0
#: How much deeper than what a garment meets the figure's own skin lies under it.
UNDER_IT = .005
#: Over what height a hem may be one with the legs' skin, in metres.
WELDED = .015
#: How near a skirt a hand hangs that swings into it with every step.
AGAINST = .06
#: How far off it a thing that hangs over a garment may lie to go with it.
OVER = .06
#: How wide a leg is, half through, by the way from the hip (0) over the knee (1) to the ankle (2), for one who is 1.65 m tall; and the hips, across and through.
_LEG = ((0, .25, .6, 1, 1.3, 1.7, 2), (.082, .080, .066, .053, .054, .040, .036))
_HIPS = (.155, .105)


def _unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-300)


# -- legs for a figure that has none under its gown ------------------------------------------------------
def _tube(rings: list[np.ndarray]) -> tuple[np.ndarray, np.ndarray]:
    """A closed skin over rings of as many points each, that turn counter-clockwise seen from where the rings go."""
    n, k = len(rings[0]), len(rings)
    P = np.concatenate([*rings, rings[0].mean(0)[None], rings[-1].mean(0)[None]])
    i = np.arange(n)
    j = (i + 1) % n
    F = [np.stack([np.full(n, n * k), j, i], 1), np.stack([np.full(n, n * k + 1), n * (k - 1) + i, n * (k - 1) + j], 1)]
    for r in range(k - 1):
        a, b, c, d = n * r + i, n * r + j, n * (r + 1) + i, n * (r + 1) + j
        F += [np.stack([a, b, d], 1), np.stack([a, d, c], 1)]
    return P, np.concatenate(F)


def stand_ins(card, legs, tall: float) -> tuple[dict, dict]:
    """Round legs and hips for a figure that says of no body under its clothes: a mesh as a file has one, which nobody sees."""
    n, by = 24, tall / 1.65
    angle = 2 * np.pi * np.arange(n) / n
    way = np.stack([np.cos(angle), np.sin(angle)], 1)
    held = [card.body["hips"], *(card.side(card.body[b], s) for s in ("left", "right") for b in ("leg", "shin"))]
    parts, shares = [], []

    def ring(z, p, wide, deep):
        r = wide * deep / np.hypot(deep * way[:, 0], wide * way[:, 1])
        return np.concatenate([p + r[:, None] * way, np.full((n, 1), z)], 1)

    hip = (legs[0][0] + legs[1][0]) / 2
    for k, z in enumerate(zs := np.linspace(hip[2] - .07 * by, hip[2] + .2 * by, 14)):
        share = np.sin(np.clip((k + .6) / 3, 0, 1) * np.pi / 2) * np.sin(np.clip((len(zs) - k - .4) / 1.5, 0, 1) * np.pi / 2)
        parts.append(ring(z, hip[:2], _HIPS[0] * by * share, _HIPS[1] * by * share))
    P, F = _tube(parts)
    points, faces = [P], [F]
    shares.append(np.eye(5)[np.zeros(len(P), int)])
    for side, leg in enumerate(legs):
        s = np.linspace(.0, 2, 44)
        middle = np.stack([np.interp(s, (0, 1, 2), leg[:, k]) for k in range(3)], 1)
        wide = np.interp(s, *_LEG) * by * np.sin(np.clip(np.minimum(np.arange(len(s)) + .6, len(s) - np.arange(len(s)) - .4) / 2.5, 0, 1) * np.pi / 2)
        rings = [ring(m[2], m[:2], w, w) for m, w in zip(middle, wide, strict=True)][::-1]
        P, F = _tube(rings)
        along = np.append(np.repeat(s[::-1], n), (2, 0))
        shin = np.clip((along - .9) / .2, 0, 1)
        shin = shin * shin * (3 - 2 * shin)
        w = np.zeros((len(P), 5))
        w[:, 1 + 2 * side], w[:, 2 + 2 * side] = 1 - shin, shin
        faces.append(F + sum(map(len, points))), points.append(P), shares.append(w)
    P, F, W = np.concatenate(points), np.concatenate(faces), np.concatenate(shares)
    across = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
    N = np.zeros_like(P)
    for k in range(3):
        np.add.at(N, F[:, k], across)
    m = dict(points=P, normals=_unit(N), faces=F, uv=np.zeros((3 * len(F), 2)), bones=np.tile(np.arange(5), (len(P), 1)), weights=W, keys=[])
    return mesh_data(m, lambda b: held[b], BODY)


def legs_of(card, bones) -> tuple[np.ndarray, np.ndarray] | None:
    """The hip, the knee and the ankle of both legs at rest, the left first."""
    if not {"leg", "shin", "foot", "hips"} <= set(card.body):
        return None
    return tuple(np.stack([np.asarray(bones[card.side(card.body[b], s)]["rest"], float)[:3, 3] for b in ("leg", "shin", "foot")]) for s in ("left", "right"))


# -- a garment, ready to be worked out ---------------------------------------------------------------------
@dataclass
class Garment:
    """The cloth that is worked out, and what is drawn of it: the garment as its maker has it, with its seams, its thickness and its lining."""

    points: np.ndarray  # n x 3, at rest in the figure's space
    faces: np.ndarray
    flat: np.ndarray  # a corner, each triangle by itself
    held: np.ndarray  # points of it that the guide holds
    among: np.ndarray  # and of each three of the guide's
    shares: np.ndarray
    far: np.ndarray
    sewn: np.ndarray  # rims that are no hem: edges
    area: float
    drawn: np.ndarray  # m x 3
    drawn_faces: np.ndarray
    uv: np.ndarray  # a corner of these
    on: np.ndarray  # of each drawn point, three of the cloth's, and where it stands over them
    over: np.ndarray


@dataclass
class Made:
    """What is drawn of a garment where its maker has given it a thickness, or hidden some of it under what lies over it: other points than its guide's."""

    points: np.ndarray
    outer: np.ndarray  # triangles
    inner: np.ndarray  # the other wall, and what joins the two at the rims
    uv: np.ndarray  # a corner of the outer's and then of the inner's


def _corner_uv(mesh: dict) -> np.ndarray:
    return np.asarray(mesh["Uvs"], float).reshape(-1, 2)[np.asarray(mesh["Indices"]).reshape(-1, 3)]


def _faces(mesh: dict) -> np.ndarray:
    return np.asarray(mesh["Vertices"], np.int64)[np.asarray(mesh["Indices"], np.int64).reshape(-1, 3)]


def garment(P: np.ndarray, F: np.ndarray, uv: np.ndarray, spacing: float, body: tuple[np.ndarray, np.ndarray, np.ndarray] | None, made: Made | None = None) -> Garment:
    """A garment that is a mesh of its own. `P`, `F`: the guide at rest, `uv` a corner of its triangles. `body`: what it lies on at rest, its points, its triangles and which of
    these hold it where it is close. `made`: what is drawn of it, where that isn't the guide itself."""
    from scipy.spatial import cKDTree

    e = even(P, sewn_up(P, F), spacing)
    far = np.full(len(e.points), np.inf)
    if body is not None:
        Q, T, holds = body
        by, share = Onto(Q, T, .01)(e.points)
        off = np.linalg.norm((share[..., None] * Q[T[by]]).sum(1) - e.points, axis=1)
        close = (off < FREE) & holds[by]
        far[close] = np.maximum(off[close] - CLOSE, 0) * FREE / (FREE - CLOSE)
    # A piece that nothing holds, where others are held, would fall to the ground: it goes with its bones.
    of = sewn_up(e.points, e.faces)
    piece = np.zeros(len(e.points), int)
    piece[e.faces] = pieces(of, edges_of(of, len(e.points))[1], np.zeros(3 * len(of), bool))[:, None]
    loose = np.bincount(piece, np.isfinite(far)) == 0
    if not loose.all():
        far[loose[piece]] = 0
    held, guide, lining = np.flatnonzero(np.isfinite(far)), F, F[:0]
    if made is not None:
        P, F, lining, uv = made.points, made.outer, made.inner, made.uv
    # It is drawn as finely as it folds: a figure's own mesh has only as many points as its shape asks for.
    side = np.repeat((0., 1.), (len(F), len(lining)))[:, None, None] * np.ones((1, 3, 1))
    still = np.zeros(len(P), bool)
    if (far == 0).any():
        used = np.unique(np.concatenate([F, lining]))
        still[used] = far[cKDTree(e.points).query(P[used])[1]] == 0
    P, all_, uv = finer(P, np.concatenate([F, lining]), np.concatenate([uv, side], 2), 1.5 * spacing, still)
    side, uv = uv[:, 0, 2] > .5, uv[..., :2]
    order = np.argsort(side, kind="stable")
    all_, uv = all_[order], uv[order]
    F, lining = all_[:int((~side).sum())], all_[int((~side).sum()):]
    way = np.zeros_like(P)
    for T in (F, lining):
        out = np.zeros_like(P)
        for k in range(3):
            np.add.at(out, T[:, k], np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]))
        mine = np.zeros(len(P), bool)
        mine[T.reshape(-1)] = True
        if T is lining:  # it faces the other way; and what shuts it at the hem goes with whatever is next to it
            out = np.where(np.abs(_unit(out)[:, 2:]) > .7, 0, -out)
            mine &= ~seen
        way[mine], seen = out[mine], mine
    used = np.unique(all_)
    on, over, beside = stands_over(e.points, e.faces, P[used], way[used], .5 * spacing)
    lost = (beside > .003) | (np.abs(over[:, 2]) > THICK)  # a fold that no even mesh of so few points has lies flat on it
    lost &= np.isin(used, F)
    if lost.any():
        by, share = Onto(e.points, e.faces, .5 * spacing)(P[used][lost])
        on[lost], over[lost] = e.faces[by], np.concatenate([share[:, 1:], np.zeros((len(share), 1))], 1)
    return Garment(e.points, e.faces, laid_flat(e.points, e.faces, np.tile((0., 0., -1.), (len(e.faces), 1))), held, guide[e.on[held]], e.share[held], far[held], np.zeros((0, 2), int), _area(e.points, e.faces),
                   P[used], np.searchsorted(used, all_), uv, on, over)


def let_go(g: Garment, places: np.ndarray, give: float = 1.25) -> Garment:
    """The garment without the holds that would tear it: `places` is where the guide has the held points as the figure stands. A sleeve that a maker's mesh hangs together with
    the side goes one way with the arm and the other with the chest, further apart than there is cloth between; there it hangs from what is held round it."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import dijkstra

    n, held = len(g.points), g.held
    E, _, _ = edges_of(g.faces, n)
    long = np.linalg.norm(g.points[E[:, 0]] - g.points[E[:, 1]], axis=1)
    net = coo_matrix((np.concatenate([long, long]), (np.concatenate([E[:, 0], E[:, 1]]), np.concatenate([E[:, 1], E[:, 0]]))), (n, n)).tocsr()
    which = np.full(n, -1)
    which[held] = np.arange(len(held))
    pairs = []
    for k in range(0, len(held), 1000):
        there = dijkstra(net, indices=held[k:k + 1000], limit=6 * np.median(long))[:, held]
        i, j = np.nonzero(np.isfinite(there))
        way, i = there[i, j], i + k
        torn = (j > i) & (np.linalg.norm(places[i] - places[j], axis=1) - g.far[i] - g.far[j] > give * way)
        pairs.append(np.stack([i[torn], j[torn]], 1))
    pairs, stays = np.concatenate([np.zeros((0, 2), int), *pairs]), np.ones(len(held), bool)
    while len(pairs):  # those first that are at odds with most
        many = np.bincount(pairs.reshape(-1), minlength=len(held))
        stays &= many < max(1, .7 * many.max())
        pairs = pairs[stays[pairs].all(1)]
    return replace(g, held=held[stays], among=g.among[stays], shares=g.shares[stays], far=g.far[stays])


def tailored(form: forms.Form, P: np.ndarray, F: np.ndarray, uv: np.ndarray, weights: np.ndarray, never: np.ndarray, arms: np.ndarray, mine: np.ndarray, other: np.ndarray, spaced, skirt: bool, strange: np.ndarray, fine: float = .007) -> tuple[Garment, tuple, np.ndarray, bool]:
    """A garment made anew from its outer form (`forms.py`): the cloth is the clean sheet, and so is what is drawn, as finely as its picture and its small forms ask for, each of its
    points as high over the cloth as the maker's surface is there. `P`, `F`, `uv`: the figure's whole skin, `weights` of its points by bone, `never`: which bones hold no cloth,
    `arms`: which are of an arm, `mine`, `other`: which triangles are said to be of it, and of another garment, `strange`: which have a colour that isn't its own.
    Last what holds it, a mesh of its own that is the sheet once more: its points, triangles and weights; which of the figure's triangles go; whether it is a draft."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import dijkstra

    wall, gone = form.wall, form.gone
    top = min(P[F[wall & gone]][..., 2].max() + .015, form.high + .2) if skirt else None
    V, G = forms.sheet(form, P, F, top)
    area = _area(V, G)
    spacing, draft = spaced(area)
    e = even(V, G, spacing)
    Q, T = _hemmed(e.points, e.faces, .3 * spacing)
    W = F[wall]
    onto, N = Onto(P, W, .004), _facing(Q, T)
    on, share = onto(Q, N)
    B = (share[..., None] * weights[W[on]]).sum(1)
    E, _, count = edges_of(T, len(Q))
    rim = E[count == 1]
    long = np.linalg.norm(Q[E[:, 0]] - Q[E[:, 1]], axis=1)
    net = coo_matrix((np.concatenate([long, long]), (E.reshape(-1, order="F"), E[:, ::-1].reshape(-1, order="F"))), (len(Q),) * 2).tocsr()
    # A skirt hangs from where it is tightest, all else from where it lies on what is under it.
    if skirt:
        still = (Q[:, 2] > form.high) | ~gone[np.flatnonzero(wall)[on]]
    else:
        near = _over(form.cells, form.body)
        still = (N[:, 2] > .4) & (near(Q) < 2 * FREE)
        still = _largest(T, still)
    if not still.any():
        raise Unfit("nothing holds it")
    from_ = dijkstra(net, indices=np.flatnonzero(still), min_only=True)
    if not skirt:  # what is called by its name and doesn't lie on it is something else, and so is what lies on the body and isn't called so
        c, across = P[F].mean(1), np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
        by, share = Onto(Q, T, .5 * spacing)(c)
        off = np.linalg.norm((share[..., None] * Q[T[by]]).sum(1) - c, axis=1)
        out = ((share[..., None] * N[T[by]]).sum(1) * across).sum(1) > 0
        gone = gone & (form.wall | (near(c) > .012)) & ((off < np.where(out, .012, THICK)) | form.apart) | mine & out & (off < .012)
    # What hangs over it by itself, a belt's end, a tassel, goes with it: it would stand in the air, led by a leg.
    c, close = P[F].mean(1), np.zeros(len(F), bool)
    if skirt:
        some = np.flatnonzero(~gone & ~form.limbs & ~other & (c[:, 2] < form.high) & (c[:, 2] > form.low) & ((weights @ arms)[F].max(1) < .5))
        if len(some):
            by, share = Onto(Q, T, .5 * spacing)(c[some])
            on_ = np.linalg.norm((share[..., None] * Q[T[by]]).sum(1) - c[some], axis=1) < OVER
            beyond = ((share * np.isin(np.arange(len(Q)), rim)[T[by]]).sum(1) > .99)[on_]
            some = some[on_]
        if len(some):  # such things are neither large nor crumbs, nor called what it is called, nor beyond its hem: that is a rest of its own outside
            whose = pieces(S := sewn_up(P, F[some]), edges_of(S, len(P))[1], np.zeros(3 * len(some), bool))
            each = forms.areas(P, F[some])
            size = np.bincount(whose, each)[whose]
            its = np.bincount(whose, each * mine[some])[whose] > .5 * size
            rest = np.bincount(whose, each * beyond)[whose] > .5 * size
            close[some[(size > .002) & (size < .03) & (~its | mine.all()) & ~rest]] = True
            gone[some[size < .03]] = True
    gone = gone | _scraps(P, F, gone, np.where(form.wall & (not skirt), 1, _over(form.cells, form.body)(P[F].mean(1))))
    # Nor does a shred of it that stands off an arm, or off a leg at the hem.
    c = P[F].mean(1)
    lies = _over(form.cells, form.body)(c) < (.01 if skirt else .02)
    if skirt:
        lies |= (c[:, 2] > form.high) | (c[:, 2] < form.low - .1) | ((weights @ arms)[F].max(1) > .5)
    gone = gone | _scraps(P, F, gone, np.ones(len(F)), .004, lies)
    free = np.clip(from_ / .05, 0, 1)[:, None]
    calm = B * ~never  # below there it goes with no leg
    B = (1 - free) * B + free * np.where(calm.sum(1, keepdims=True) > .05, calm / np.maximum(calm.sum(1, keepdims=True), 1e-9), 0)
    M = forms.neighbours(T, len(Q))
    for _ in range(12):
        B = np.where(from_[:, None] > 0, .5 * B + .5 * (M @ B), B)
    B /= np.maximum(B.sum(1, keepdims=True), 1e-9)
    far = np.where(still, 0, .5 * from_)
    held = np.flatnonzero((from_ < ROPE) & (B.sum(1) > .5))
    # What of it each point is on, for a pin's place is said by three.
    corner = np.full(len(Q), -1)
    corner[T.reshape(-1)] = np.arange(3 * len(T))
    turn = (np.arange(3) + corner[held][:, None] % 3) % 3
    among = T[corner[held] // 3][np.arange(len(held))[:, None], turn]
    shares = np.tile((1., 0., 0.), (len(held), 1))
    sewn = rim[still[rim].all(1)]

    D, DT, over = _halved(Q, T, max(1, int(np.ceil(spacing / fine))))
    D0 = (over[1][..., None] * Q[over[0]]).sum(1)
    n = (over[1][..., None] * N[over[0]]).sum(1)
    at, by = onto(D0, n)
    q = (by[..., None] * P[W[at]]).sum(1)
    right = (np.cross(P[W[at][:, 1]] - P[W[at][:, 0]], P[W[at][:, 2]] - P[W[at][:, 0]]) * n).sum(1) > 0
    high = np.where(right, np.clip(((q - D0) * n).sum(1), -HIGH, HIGH), 0)
    # And it is nowhere steeper than so: beside an edge that stands off, a point more or less far would be a splinter.
    E, _, _ = edges_of(DT, len(D0))
    long, high = STEEP * np.linalg.norm(D0[E[:, 0]] - D0[E[:, 1]], axis=1), np.array((np.maximum(high, 0), np.maximum(-high, 0)))
    for _ in range(int(HIGH / fine) + 4):
        for a, b in (E.T, E.T[::-1]):
            for k in range(2):
                np.minimum.at(high[k], a, high[k][b] + long)
    high = high[0] - high[1]
    kept = ~gone[np.flatnonzero(wall)[at]]  # under what stays of the figure there it lies a little lower
    K = forms.neighbours(DT, len(D0))
    under = kept.astype(float)
    for _ in range(3):
        under = K @ under
    high -= .003 * np.minimum(1, 2 * under)
    if (odd := _specks(P, F, strange & wall)).any() and not odd[wall].all():  # a spot of the leg's colour on it would look like a hole
        U = _pictured(P, F[wall & ~odd], uv[wall & ~odd], Onto(P, F[wall & ~odd], .004), D0, n, DT)
    else:
        U = _pictured(P, W, uv[wall], onto, D0, n, DT)
    # It has a thickness: another wall under it, and what joins the two at its rims.
    _, of, count = edges_of(DT, len(D0))
    row, col = np.nonzero(count[of] == 1)
    a, b, m = DT[row, col], DT[row, (col + 1) % 3], len(D0)
    faces = np.concatenate([DT, DT[:, ::-1] + m, np.stack([b, a, a + m], 1), np.stack([b, a + m, b + m], 1)])
    ua, ub = U[row, col], U[row, (col + 1) % 3]
    uvs = np.concatenate([U, U[:, ::-1], np.stack([ub, ua, ua], 1), np.stack([ub, ua, ub], 1)])
    on_, w = np.tile(over[0], (2, 1)), np.tile(over[1], (2, 1))
    up = np.concatenate([high, high - SHEET])
    drawn = (w[..., None] * (Q[on_] + up[:, None, None] * N[on_])).sum(1)
    over = np.concatenate([w[:, 1:], up[:, None]], 1)
    if close.any():
        used, more = np.unique(F[close], return_inverse=True)
        its, high, _ = stands_over(Q, T, P[used], np.zeros((len(used), 3)), .5 * spacing)
        faces, uvs = np.concatenate([faces, more.reshape(-1, 3) + len(drawn)]), np.concatenate([uvs, uv[close]])
        drawn, on_, over = np.concatenate([drawn, P[used]]), np.concatenate([on_, its]), np.concatenate([over, high])
    g = Garment(Q, T, laid_flat(Q, T, np.tile((0., 0., -1.), (len(T), 1))), held, among, shares, far[held], sewn, _area(Q, T), drawn, faces, uvs, on_, over)
    return g, (Q, T, B), gone, draft


class Unfit(ValueError):
    """That a garment can't be worked out as cloth, and why."""


class GarmentWarning(UserWarning):
    """GARMENT_NOT_CLOTH (a registered warning code), at the author's line."""

    def __init__(self, message: str):
        self.code, self.text = "GARMENT_NOT_CLOTH", message
        super().__init__(message)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


def _largest(T: np.ndarray, some: np.ndarray) -> np.ndarray:
    """Of some points of a mesh those of the pieces that count: none that is less than a tenth of the largest."""
    F = T[some[T].all(1)]
    if not len(F):
        return some & False
    of = pieces(F, edges_of(F, len(some))[1], np.zeros(3 * len(F), bool))
    size = np.bincount(of)
    out = np.zeros(len(some), bool)
    out[F[(size > .1 * size.max())[of]]] = True
    return out


def _scraps(P: np.ndarray, F: np.ndarray, gone: np.ndarray, off: np.ndarray, most: float = .01, but: np.ndarray | None = None) -> np.ndarray:
    """What hung together with triangles that go and with little else, less than so many m2 of it, and lies off the body, by `off`: it would go with a limb. `but`: some
    triangles that stay, and by which nothing else is held."""
    S = sewn_up(P, F)
    _, of, count = edges_of(S, len(P))
    taken = np.bincount(of[gone].reshape(-1), minlength=len(count)) > 0
    whose = pieces(S, of, taken if but is None else taken | (np.bincount(of[but].reshape(-1), minlength=len(count)) > 0))
    lost, size = np.bincount(whose, taken[of].any(1)) > 0, np.bincount(whose, area := forms.areas(P, F))
    return (~gone if but is None else ~gone & ~but) & (lost & (size < most) & (np.bincount(whose, area * off) > .006 * size))[whose]


def _specks(P: np.ndarray, F: np.ndarray, some: np.ndarray, most: float = .004) -> np.ndarray:
    """Those of some triangles that hang together in small pieces."""
    if not some.any():
        return some
    S = sewn_up(P, F[some])
    whose = pieces(S, edges_of(S, len(P))[1], np.zeros(3 * len(S), bool))
    out = some.copy()
    out[some] = (np.bincount(whose, forms.areas(P, F[some])) < most)[whose]
    return out


def _hemmed(P: np.ndarray, T: np.ndarray, least: float) -> tuple[np.ndarray, np.ndarray]:
    """A sheet without the slivers along its rims, triangles that are less high than so much: a cloth's shortest edge says how short its steps are."""
    while len(T):
        _, of, count = edges_of(T, len(P))
        long = np.linalg.norm(P[T] - P[np.roll(T, -1, 1)], axis=2)
        high = np.linalg.norm(np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]), axis=1) / long.max(1)
        rims = (count[of] == 1).sum(1)
        go = (rims > 0) & ((high < least) | (long.min(1) < least)) | (rims > 1) & (high < 2 * least)
        if not go.any():
            break
        T = T[~go]
    used, T = np.unique(T, return_inverse=True)
    return P[used], T.reshape(-1, 3)


def _over(cells, filled):
    """How far places are from what is filled."""
    from scipy import ndimage

    off = ndimage.distance_transform_edt(~filled).astype(np.float32) * cells.size

    def at(p):
        i = cells.of(p)
        return off[i[:, 0], i[:, 1], i[:, 2]]
    return at


def _halved(P, T, n: int):
    """Each triangle in n x n: the points' places, the triangles, and of each point three of the old ones and its shares in them."""
    i, j = np.divmod(np.arange((n + 1) ** 2), n + 1)
    keep = i + j <= n
    i, j = i[keep], j[keep]
    number = np.full((n + 2, n + 2), -1)
    number[i, j] = np.arange(len(i))
    small = [(number[a, b], number[a + 1, b], number[a, b + 1]) for a in range(n) for b in range(n - a)]
    small += [(number[a + 1, b], number[a + 1, b + 1], number[a, b + 1]) for a in range(n) for b in range(n - a - 1)]
    share = np.stack([n - i - j, i, j], 1) / n
    # One point where triangles meet: named by its old points and its shares in them, in the order of their numbers.
    of = np.repeat(T, len(i), 0)
    w = np.rint(np.tile(share, (len(T), 1)) * n).astype(np.int64)
    of = np.where(w > 0, of, -1)
    order = np.argsort(of, 1)
    key = np.concatenate([np.take_along_axis(of, order, 1), np.take_along_axis(w, order, 1)], 1)
    _, first, new = np.unique(key, axis=0, return_index=True, return_inverse=True)
    new = new.reshape(len(T), -1)
    faces = new[:, np.array(small)].reshape(-1, 3)
    on = np.repeat(T, len(i), 0)[first]
    shares = np.tile(share, (len(T), 1))[first]
    return (shares[..., None] * P[on]).sum(1), faces, (on, shares)


def _pictured(P, W, uv, onto: Onto, D, n, DT) -> np.ndarray:
    """The picture's coordinates of a mesh laid over another, a corner: all three of a triangle's in one piece of the picture, that which its middle lies on."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    # The pieces of the picture: triangles that share an edge there and in space.
    key = np.concatenate([np.round(P[W.reshape(-1)] * 2e5), np.round(uv.reshape(-1, 2) * 2e5)], 1).astype(np.int64)
    same = np.unique(key, axis=0, return_inverse=True)[1].reshape(-1)
    chart = connected_components(coo_matrix((np.ones(len(same)), (np.repeat(np.arange(len(W)), 3), len(W) + same)), (len(W) + len(same),) * 2), directed=False)[1][:len(W)]
    middle, way = D[DT].mean(1), n[DT].mean(1)
    mine = chart[onto(middle, way)[0]]
    out = np.empty((len(DT), 3, 2))
    k = min(24, len(onto.whose))
    for c in range(3):
        p, w = D[DT[:, c]], n[DT[:, c]]
        near = onto.whose[onto.tree.query(p, k)[1].reshape(len(p), k)]
        q = P[W[near]]
        share = nearest_on(p[:, None], q[..., 0, :], q[..., 1, :], q[..., 2, :])
        off = (((share[..., None] * q).sum(2) - p[:, None]) ** 2).sum(-1)
        off = off + 1e3 * (chart[near] != mine[:, None]) + ((np.cross(q[..., 1, :] - q[..., 0, :], q[..., 2, :] - q[..., 0, :]) * w[:, None]).sum(-1) < 0)
        best = off.argmin(1)
        rows = np.arange(len(p))
        out[:, c] = (share[rows, best][..., None] * uv[near[rows, best]]).sum(1)
        lost = off[rows, best] > 500
        if lost.any():  # none of that piece is near: the middle's own place
            f, s_ = onto(middle[lost], way[lost])
            out[lost, c] = (s_[..., None] * uv[f]).sum(1)
    return out


def _inside(Q: np.ndarray, T: np.ndarray, p: np.ndarray) -> np.ndarray:
    """Whether places lie in what a skin shuts in: by how much of all that is seen from there it covers. The way that its nearest triangle faces says it only close by."""
    out = np.zeros(len(p), bool)
    a, b, c = (Q[T[:, k]].astype(np.float32) for k in range(3))
    step = max(1, 4_000_000 // max(len(T), 1))
    for k in range(0, len(p), step):
        x, y, z = (v[None] - p[k:k + step, None].astype(np.float32) for v in (a, b, c))
        lx, ly, lz = (np.sqrt(np.einsum("ijk,ijk->ij", v, v)) for v in (x, y, z))
        dot = lambda u, v: np.einsum("ijk,ijk->ij", u, v)  # noqa: E731
        up = dot(x, np.cross(y, z))
        out[k:k + step] = np.arctan2(up, lx * ly * lz + dot(x, y) * lz + dot(y, z) * lx + dot(z, x) * ly).sum(1) > np.pi  # half of each angle
    return out


def _given_way(got: tuple[dict, dict], wall: np.ndarray, by: float = .003, most: float = .025) -> tuple[dict, dict]:
    """What a garment meets, drawn in where the garment at rest goes through it: its `wall`'s places are then all outside. A garment is right as it was made, and
    of a body under it nobody sees whether that is a little thinner; moved out of the body point by point the cloth would be torn. Only what is shut all round
    has an inside."""
    A, meta = got
    Q, T = np.asarray(A["points"], float).copy(), np.asarray(A["corners"], np.int64).reshape(-1, 3)
    E, _, count = edges_of(T, len(Q))
    wall = wall[((wall > Q.min(0) - by) & (wall < Q.max(0) + by)).all(1)]
    if not (count == 2).all() or not len(wall):
        return got
    a, b = np.concatenate([E[:, 0], E[:, 1]]), np.concatenate([E[:, 1], E[:, 0]])
    ways = np.maximum(np.bincount(a, minlength=len(Q)), 1)
    moved, within = False, None
    for _ in range(16):
        N = _facing(Q, T)
        on, share = Onto(Q, T, .01)(wall)
        at, out = (share[..., None] * Q[T[on]]).sum(1), _unit((share[..., None] * N[T[on]]).sum(1))
        need = by - ((wall - at) * out).sum(1)
        if within is None:  # far from it a place may seem to lie behind it that doesn't, as in front of where two legs part
            within = need > by
            within[within] = _inside(Q, T, wall[within])
            within &= np.linalg.norm(wall - at, axis=1) < most  # deeper in there it is a scrap that a machine left, no wall
            some = need > -most
            wall, at, on, need, within = (x[some] for x in (wall, at, on, need, within))
        some = (need > 1e-4) & ((need <= by) & (np.linalg.norm(wall - at, axis=1) < 2 * by) | (need > by) & within)
        if not some.any():
            break
        into = np.zeros(len(Q))
        np.maximum.at(into, T[on[some]].reshape(-1), np.repeat(np.minimum(need[some], .01), 3))
        for _ in range(3):  # and what is round it, so that it stays smooth
            into = np.maximum(into, np.bincount(a, into[b], len(Q)) / ways)
        Q -= into[:, None] * N
        moved = True
    return (A | {"points": Q, "normals": _facing(Q, T).astype(np.float32)}, meta) if moved else got


def _area(P, F) -> float:
    return float(np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1).sum() / 2)


def skin_of(file, mesh: str) -> record.Skin:
    """A mesh of the figure's as it is, with the coordinates of its picture."""
    look = file.looks.get(mesh, {})
    return record.skin(file.skins, mesh, None, look.get("low", (0, 0)), look.get("tiles", (1, 1)))


def cut_out(s: record.Skin, keep: np.ndarray) -> bytes:
    """The bytes of a skin's mesh with some of its triangles alone."""
    m = dict(s.mesh[0])
    m["Indices"] = np.asarray(m["Indices"]).reshape(-1, 3)[keep]
    return record.mesh_bytes(m)


# -- what a figure wears ---------------------------------------------------------------------------------
@dataclass
class Worn:
    """A garment and all that its run asks of the figure. A skin is named with the bytes of the triangles of it that are meant, None: all; and how
    often its faces are divided."""

    name: str
    mesh: str  # the figure's that it is, or is cut out of
    keep: np.ndarray | None  # which of its triangles stay, where it is cut out
    cloth: Garment
    guide: tuple[str, bytes | None, int]
    meets: list[tuple[str, bytes | None, int]]
    unseen: dict  # skins that are made for it: their arrays, and what is said of them
    draft: bool = False
    drawn_in: np.ndarray | None = None  # by how much each point of that mesh is drawn in under it
    fills: str | None = None  # a skin that is seen with that mesh, where the figure has none under it

    def __deepcopy__(self, memo):
        return self


def said_of(cloth, card, meshes, name: str) -> dict:
    """Which garments there are and what each is told, by name: what `P.Figure(cloth=...)` says on top of the card's `[cloth]`."""
    from palladion.three_d.cloth import Fabric

    own = {n: dict(of) for n, of in card.data.get("cloth", {}).items()}
    if cloth is None or cloth is True:
        if cloth and not own:
            return {"skirt": {}}
        return own
    if cloth is False:
        return {}
    if isinstance(cloth, (str, Fabric)):
        return {n: of | {"of": cloth} for n, of in own.items()} or {"skirt": {"of": cloth}}
    if not isinstance(cloth, dict):
        raise TypeError(f"P.Figure(cloth={cloth!r}): a fabric for all that it wears loosely, {{'gown': 'silk', 'scarf': False}} by its garments' names, or False: all goes with its bones")
    for n, how in cloth.items():
        if n not in own:
            mine = [m for m in meshes if m == n] or [m for m in meshes if n.lower() in m.lower()]
            if len(mine) != 1 and n not in ("skirt", "gown"):
                there = [*own, *(m for m in meshes if m not in (*card.clear, *card.inside))]
                raise KeyError(f"P.Figure({name!r}, cloth={{{n!r}: ...}}): it wears no {n!r}: there are {', '.join(there)}")
            own[n] = {"mesh": mine[0]} if len(mine) == 1 else {}
        if how is None or how is False:
            del own[n]
        elif how is not True:
            how = how if isinstance(how, dict) else {"of": how}
            if odd := sorted(set(how) - {"of", "touches", "inertia", "settle", "hem", "spacing"}):
                raise TypeError(f"P.Figure({name!r}, cloth={{{n!r}: ...}}): {odd[0]!r} is nothing that is said of a garment: of, touches, inertia, settle, hem and spacing are")
            own[n] |= how
    return own


def _as_it_stands(file, name: str, levels: int, state=None):
    """A mesh in the figure's space, at rest or in some state of its rig, divided so often: its points, triangles, and the picture's coordinates of their corners."""
    K = file.skins
    m = K.mesh(name)
    P = K.points(name, file.rig({}, 1) if state is None else state, "cage")[0]
    P = record._moved(m.own[0] if m.own else None, P)
    look = file.looks.get(m.of, {})
    sizes, corners, own = K.cage(name)
    uv = (m.uv[own] - look.get("low", (0, 0))) / look.get("tiles", (1, 1))
    if levels and any(s["kind"] == "subdivide" for s in m.meta["stages"]):
        way = K.division(name, levels)
        P, uv, sizes, corners = way(P), _finer(sizes, uv, levels), way.sizes, way.corners
    fan = _fans(sizes)
    return P, corners[fan], uv[fan]


def _as_made(file, name: str, levels: int) -> Made | None:
    """The same of a garment with its thickness and without what is hidden of it; None where it has neither, and is as its guide is."""
    K = file.skins
    m, sizes = K.mesh(name), K.cage(name)[0]
    if not m.hidden.any() and not any(s["kind"] == "solidify" for s in m.meta["stages"]):
        return None
    P, F, uv = _as_it_stands(file, name, levels)
    # The outer wall's faces come first (`Skins.cage`), and each has given one for each of its corners, and those four each.
    outer = int((np.bincount(np.repeat(np.arange(len(m.face_sizes)), m.face_sizes), m.hidden[m.corners]) == 0).sum())
    if levels:
        face, by = np.repeat(np.arange(len(sizes)), sizes), 4 ** (levels - 1)
        fan = _fans(np.full(len(face) * by, 4))[:, 0] // 4 // by
        face = face[fan]
    else:
        face = np.repeat(np.arange(len(sizes)), sizes)[_fans(sizes)[:, 0]]
    out = face < outer
    return Made(P, F[out], F[~out], np.concatenate([uv[out], uv[~out]]))


def _fans(sizes: np.ndarray) -> np.ndarray:
    start = np.cumsum(sizes) - sizes
    return np.concatenate([np.stack([start[sizes > k + 1], start[sizes > k + 1] + k, start[sizes > k + 1] + k + 1], 1) for k in range(1, int(sizes.max()) - 1)])


def _bared(file, name: str) -> tuple[dict, dict]:
    """A mesh without its thickness, and whole where its clothes hide some of it."""
    m = file.skins.mesh(name)
    A = {k: getattr(m, k) for k in ("points", "face_sizes", "corners", "uv", "slot", "edges", "crease", "hidden", "weight_point", "weight_group", "weight", "normals", "smooth_faces", "sharp", "smooth") if hasattr(m, k)}
    A["hidden"], A["slot"] = np.zeros(m.n, bool), np.zeros(len(m.face_sizes), np.int32)
    for i, k in enumerate(m.keys):
        A[f"key{i}.at"], A[f"key{i}.by"] = k[4], k[5]
    return A, m.meta | {"of": name, "stages": [s for s in m.meta["stages"] if s["kind"] not in ("mask", "solidify")]}


@contextlib.contextmanager
def _bare(file, name: str):
    """The name of such a one while something is asked of it: its points are those that its weights are of."""
    K = file.skins
    K.hide(whole := f"cloth: all of {name}", *_bared(file, name))
    try:
        yield whole
    finally:
        del K.unseen[whole]


def _hidden(K, unseen: dict, role: str, got: tuple[dict, dict]) -> str:
    """Takes a mesh that is made for a garment among the figure's, and among the garment's own `unseen`. Its name is what it is for and what it is: the figure's file
    is every figure's of that name, and its skins and its programs are kept by their names, so that another spacing's is another."""
    A, meta = got
    what = hashlib.sha256(repr(meta).encode())
    for k in sorted(A):
        what.update(f"{k} {A[k].dtype} {A[k].shape}".encode() + np.ascontiguousarray(A[k]).tobytes())
    name = f"{role} {what.hexdigest()[:12]}"
    unseen[name] = got
    if name not in K.unseen:
        K.hide(name, *got)
    return name


def _met(file, name: str, spacing: float, only: np.ndarray | None = None, but: tuple[dict, set] | None = None) -> tuple[dict, dict] | None:
    """A mesh of the figure's, or some of its triangles, as cloth meets it: of triangles about as large as the cloth's own, or thousands of small ones would
    lie near each of its points; bent by its bones alone. `but`: what goes with some of the rig's bones is left out; None where nothing else is there."""
    K = file.skins
    m = K.mesh(name)
    levels = min(1, max((int(s["levels"]) for s in m.meta["stages"] if s["kind"] == "subdivide"), default=0))
    W = np.zeros((m.n, len(m.meta["groups"])))
    np.add.at(W, (m.weight_point, m.weight_group), m.weight)
    with _bare(file, name) as whole:
        P, F, _ = _as_it_stands(file, whole, levels)
        if levels:
            W = K.division(whole, levels)(W)
    F = sewn_up(P, F if only is None else F[only])
    if but and (gone := (W @ _under(m.meta["groups"], *but))[F].sum(1) >= 1.5).any():
        shut = (edges_of(F, len(P))[2] == 2).all()
        F = F[~gone]
        if shut and len(F):
            P, F, W = _shut(P, F, W)
    if not len(F):
        return None
    e = even(P, F, spacing, rounds=2)
    T = F[e.on]
    W = (e.share[..., None] * W[T]).sum(1)
    W = np.where(W < .01, 0, W)
    names = m.meta["groups"]
    volume = any(s.get("volume") for s in m.meta["stages"] if s["kind"] == "skin")
    return mesh_data(dict(points=e.points, normals=_facing(e.points, e.faces), faces=e.faces, uv=np.zeros((3 * len(e.faces), 2)), bones=np.tile(np.arange(len(names)), (len(W), 1)), weights=W, keys=[]), names.__getitem__, name, volume)


def _shut(P: np.ndarray, F: np.ndarray, W: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """A skin that something was taken off, with a lid over each of the holes: what is shut has an inside."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    _, of, count = edges_of(F, len(P))
    a, b = (x.reshape(-1)[count[of.reshape(-1)] == 1] for x in (F, np.roll(F, -1, 1)))
    whose = connected_components(coo_matrix((np.ones(len(a)), (a, b)), (len(P), len(P))), directed=False)[1][a]
    for k in np.unique(whose):
        x, y = a[whose == k], b[whose == k]
        F = np.concatenate([F, np.stack([y, x, np.full(len(x), len(P))], 1)])
        P, W = np.concatenate([P, P[x].mean(0)[None]]), np.concatenate([W, W[x].mean(0)[None]])
    return P, F, W


def _under(names, bones, tops) -> np.ndarray:
    """Which bones are some, or hang from them."""
    def under(b):
        while b is not None:
            if b in tops:
                return True
            b = bones[b].get("parent") if b in bones else None
        return False
    return np.array([under(b) for b in names] or [False])


def _mitten(plain, hand: str, meshes, spacing: float) -> tuple[dict, dict] | None:
    """A hand as cloth meets it: what a mitten drawn over it would be, as it hangs when nothing is said of it, stiff from the wrist on. Fingers would take
    hold of every fold that they pass."""
    from scipy.spatial import ConvexHull

    file, S, some = plain.file, plain.state(), []
    for name in meshes:
        m = file.skins.meshes[name]
        with _bare(file, name) as whole:
            P = record._moved(m.own[0] if m.own else None, file.skins.points(whole, S, "cage")[0])
        some.append(P[_led_by(m, plain.rig.bones, {hand}) > .5])
    P = np.concatenate(some) if some else np.zeros((0, 3))
    if len(P) < 8:
        return None
    back = np.asarray(plain.rig.bones[hand]["rest"], float) @ np.linalg.inv(S.matrix(hand)[0])
    P = P @ back[:3, :3].T + back[:3, 3]
    hull = ConvexHull(P)
    F = hull.simplices.astype(np.int64)
    inside = (np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]) * hull.equations[:, :3]).sum(1) < 0
    F[inside] = F[inside][:, ::-1]
    used, F = np.unique(F, return_inverse=True)
    e = even(P[used], F.reshape(-1, 3), spacing)
    return mesh_data(dict(points=e.points, normals=_facing(e.points, e.faces), faces=e.faces, uv=np.zeros((3 * len(e.faces), 2)), bones=np.zeros((len(e.points), 1), int), weights=np.ones((len(e.points), 1)), keys=[]), lambda b: hand, next(iter(meshes)))


def _facing(P: np.ndarray, F: np.ndarray) -> np.ndarray:
    N, across = np.zeros_like(P), np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
    for k in range(3):
        np.add.at(N, F[:, k], across)
    return _unit(N)


def _led_by(m, bones, tops) -> np.ndarray:
    """How much of each point of a mesh goes with some bones and all that hangs from them."""
    mine = _under(m.meta["groups"], bones, tops)
    got, all_ = (np.bincount(m.weight_point, m.weight * w, m.n) for w in (mine[m.weight_group], 1.0))
    return got / np.maximum(all_, 1e-9)


def dressed(plain, name: str, says: dict, spaced, meshes, beside=()) -> Worn:
    """`says`: a card's table of a garment. `beside`: other parts of its mesh that are cloth too. `spaced`: from its area to how far apart its points lie."""
    file, card, B = plain.file, plain.card, plain.rig.bones
    K, mesh = file.skins, says.get("mesh", "figure" if "figure" in file.skins.meshes else None)
    if mesh is None or mesh not in K.meshes:
        raise KeyError(f"the garment {name!r} of {plain.name!r} is of the mesh {mesh!r}, and there is none")
    m, unseen = K.meshes[mesh], {}
    if len(np.unique(m.slot)) > 1:
        raise NotImplementedError(f"the garment {name!r} of {plain.name!r}: its mesh {mesh!r} has more than one material, which can't be cloth yet")
    ends = lambda *parts: {card.side(card.body[b], s) for b in parts if b in card.body and isinstance(card.body[b], str) for s in ("left", "right")}  # noqa: E731
    legs, hands = ends("leg", "shin", "foot"), ends("hand")
    part, whole = says.get("part"), "part" not in says and "mesh" in says
    levels = max((int(s["levels"]) for s in m.meta["stages"] if s["kind"] == "subdivide"), default=0)
    if not whole:
        if levels:
            raise NotImplementedError(f"the garment {name!r} of {plain.name!r} is a part of {mesh!r}, whose faces are divided: make it a mesh of its own")
        g, keep, guide, meets, draft, drawn_in, fills = _made_anew(plain, name, mesh, part, beside, spaced, unseen, legs, hands, meshes)
        return Worn(name, mesh, keep, g, (guide, None, 0), meets, unseen, draft, drawn_in, fills)
    guide = _hidden(K, unseen, f"cloth: {mesh}, as its guide", _bared(file, mesh))
    P, F, uv = _as_it_stands(file, guide, levels)
    spacing, draft = spaced(_area(P, F))
    holds, used = [], np.unique(F)
    meets = _beside(plain, mesh, meshes, P[used], _facing(P, F)[used], _sampled(P, F, spacing), spacing, hands, unseen, holds)
    body = None
    if holds:
        start = np.cumsum([0, *(len(q) for q, *_ in holds)])
        held = [by[T].max(1) < .5 for _, T, by in holds]
        body = np.concatenate([q for q, *_ in holds]), np.concatenate([T + a for (_, T, _), a in zip(holds, start)]), np.concatenate(held)
    g = garment(P, F, uv, spacing, body, _as_made(file, mesh, levels))
    if len(g.held):
        at, _, _ = _as_it_stands(file, guide, levels, plain.state())
        g = let_go(g, (g.shares[..., None] * at[g.among]).sum(1))
    return Worn(name, mesh, None, g, (guide, None, levels), meets, unseen, draft)


def _sampled(P, F, spacing) -> np.ndarray:
    """Places on a garment's wall about as close as the cloth's points will lie on it."""
    Q, T, _ = finer(P, F, np.zeros((len(F), 3, 0)), 1.5 * spacing)
    Q = Q[np.unique(T)]
    return Q[np.unique(np.floor(Q / (.7 * spacing)).astype(np.int64), axis=0, return_index=True)[1]]


def _beside(plain, mesh: str, meshes, near, facing, wall, spacing: float, hands, unseen: dict, holds: list | None = None, joins=lambda got: False, but=()) -> list:
    """What a garment meets of the figure's other meshes and of its hands: `near` are its points and `facing` how they face, `wall` places on it. `holds` takes what it may be held by.
    `joins` is asked of each whether it is a part of something else that is met. `but`: bones of arms that it doesn't meet."""
    from scipy.spatial import cKDTree

    file, card, B, K, out = plain.file, plain.card, plain.rig.bones, plain.file.skins, []
    to = cKDTree(near)
    ends = {card.side(card.body[b], s) for b in ("leg", "shin", "foot") if isinstance(card.body.get(b), str) for s in ("left", "right")}
    for other in (*meshes, *file.apart):
        o = K.meshes[other]
        if other == mesh or other in card.clear or other in card.inside or file.looks.get(other, {}).get("alpha"):
            continue
        some = o.points if o.own is None else record._moved(o.own[0], o.points)
        off, at = to.query(some)
        if off.min() > .2:
            continue
        close = off < .04
        if close.any() and np.median(((some[close] - near[at[close]]) * facing[at[close]]).sum(1)) > 0:
            continue  # it lies over the garment
        if (got := _met(file, other, max(spacing, .008), but=(B, {*hands, *but}))) is None:
            continue
        got = _given_way(got, wall)
        if other not in file.apart and joins(got):
            continue
        # Those that are apart are met as the scene's own solids that they are.
        n = _hidden(K, unseen if (its := other not in file.apart) else {}, f"cloth: {other}", got)
        if its:
            out.append((n, None, 0))
        if holds is not None and close.any():
            Q, T, _ = _as_it_stands(file, n, 0)
            holds.append((Q, T, _led_by(K.unseen[n], B, ends)))
    for hand in sorted(set(hands) - set(but)):
        if (got := _mitten(plain, hand, dict.fromkeys((mesh, *meshes)), max(.6 * spacing, .008))) is not None:
            got = _given_way(got, wall)
            if not joins(got):
                out.append((_hidden(K, unseen, f"cloth: {hand}, as a mitten", got), None, 0))
    return out


def _shares_of(m, names: list) -> np.ndarray:
    """How much each of some bones has of each point of a mesh."""
    out, number = np.zeros((m.n, len(names))), {n: i for i, n in enumerate(names)}
    np.add.at(out, (m.weight_point, np.array([number[g] for g in m.meta["groups"]] or [0])[m.weight_group]), m.weight)
    return out / np.maximum(out.sum(1, keepdims=True), 1e-9)


def _as_the_legs(file, mesh: str, uv: np.ndarray, wall: np.ndarray, legs: np.ndarray, size: np.ndarray) -> np.ndarray:
    """Which triangles have the colour of what is on the legs and not the garment's own; none where the two are no two colours."""
    own = file.looks.get(mesh, {}).get("picture", f"{mesh}/color")
    if own not in file.pictures or not legs.any() or not wall.any():
        return np.zeros(len(uv), bool)
    p = file.pictures[own]
    at = np.einsum("ck,nkx->ncx", np.array([(4, 1, 1), (1, 4, 1), (1, 1, 4), (2, 2, 2)]) / 6, uv) % 1
    c = p[np.minimum((at[..., 1] * p.shape[0]).astype(int), p.shape[0] - 1), np.minimum((at[..., 0] * p.shape[1]).astype(int), p.shape[1] - 1), :3].astype(float).mean(1)

    def middle(on):
        order = np.argsort(c[on], 0)
        so_far = np.cumsum(size[on][order], 0)
        return np.array([c[on][order[np.searchsorted(so_far[:, k], so_far[-1, k] / 2), k], k] for k in range(3)])

    a, b = middle(legs), middle(wall)
    off = lambda q, on: np.average(np.linalg.norm(c[on] - q, axis=1), weights=size[on])  # noqa: E731
    if np.linalg.norm(a - b) < 1.5 * max(off(a, legs), off(b, wall)):
        return np.zeros(len(uv), bool)
    return np.linalg.norm(c - a, axis=1) < .5 * np.linalg.norm(c - b, axis=1)


def _made_anew(plain, name: str, mesh: str, part: str | None, beside, spaced, unseen: dict, legs, hands, meshes) -> tuple:
    """A garment that is a part of the figure's one skin (`tailored`): it, which triangles of the skin stay, the name of what holds it, what it meets, whether
    it is a draft, by how much the skin's points are drawn in under it, and the name of what is drawn under it besides."""
    file, card, B, K = plain.file, plain.card, plain.rig.bones, plain.file.skins
    m, s = K.meshes[mesh], skin_of(file, mesh)
    P, F, uv = s.rest, _faces(s.mesh[0]), _corner_uv(s.mesh[0])
    named = m.meta.get("parts")
    if part is not None and (not named or not {part} <= set(named)):
        raise KeyError(f"the garment {name!r} of {plain.name!r}: {mesh!r} has no part {part!r}; it has {', '.join(named or ('none',))}")
    if (stands := legs_of(card, B)) is None:
        raise Unfit("the figure's card names no legs, about which it would hang")
    mine, other, unsure = np.ones(len(F), bool), *np.zeros((2, len(F)), bool)
    if part is not None:
        of = np.asarray(m.part)[np.repeat(np.arange(len(m.face_sizes)), m.face_sizes)[_fans(m.face_sizes)[:, 0]]]
        mine, other = of == named.index(part), np.isin(of, [named.index(n) for n in beside if n in named])
        unsure = of == (named.index("inside") if "inside" in named else -1)
    tall = float(plain.size[1][2] - plain.size[0][2])
    U = K.unseen.get(BODY) or Mesh(BODY, *stand_ins(card, stands, tall))
    under = U.points, U.corners.reshape(-1, 3)
    S, size = sewn_up(P, F), forms.areas(P, F)
    about = [o.points if o.own is None else record._moved(o.own[0], o.points) for n in meshes if n != mesh for o in (K.meshes[n],)]
    room = np.concatenate([p[np.linalg.norm(p - np.clip(p, P.min(0), P.max(0)), axis=1) < .25] for p in about] or [P[:0]])
    levels = forms.Levels(P, S, other, unsure, stands, under, room)
    form, skirt = forms.skirted(levels, tall), True
    if form is not None and part is not None:
        its = form.wall & form.gone
        if size[its & mine].sum() < .2 * size[its].sum() or levels.round_both(mine, form.low, form.high) < levels.round_both(other, form.low, form.high):
            form = None  # something else goes round both its legs
    if form is None:
        if part is None:
            raise ValueError(f"{plain.name!r} wears no skirt or gown: nothing of {mesh!r} goes round both its legs at once")
        levels = forms.Levels(P, S, mine, unsure, stands, under, room)
        form, skirt = forms.caped(levels, mine), False
    open_, theirs = np.zeros((2, len(F)), bool)
    if skirt:  # what most of its legs is called, and what looks as they do
        theirs = _as_the_legs(file, mesh, uv, form.wall & form.gone, form.limbs, size)
        if part is not None:
            much = np.bincount(of[form.limbs], size[form.limbs], len(named)) / max(size[form.limbs].sum(), 1e-12)
            theirs = theirs | np.isin(of, np.flatnonzero(much > .3)) & ~mine
        open_ = forms.opened(form, P, F, S, theirs)
    if form.welded >= WELDED:  # freed of them it would leave a brim on each leg
        raise Unfit("its hem is one with what is on the legs in the figure's mesh, and can't hang free of it")
    names = list(dict.fromkeys([*m.meta["groups"], *U.meta["groups"], *(g for n in meshes for g in K.meshes[n].meta["groups"]), *sorted(hands)]))
    W, never = _shares_of(m, names), _under(names, B, legs)
    arms = _under(names, B, {card.side(card.body[b], s) for b in ("arm", "forearm", "hand") if isinstance(card.body.get(b), str) for s in ("left", "right")})
    g, (Q, T, held), gone, draft = tailored(form, P, F, uv, W, never, arms, mine, other, spaced, skirt, theirs & form.wall)
    looks_so, took = ~gone & ~mine & ~unsure, np.zeros(len(F), bool)
    if not skirt:  # its inner side goes too, whatever of it hangs on an arm or a back, and what is well under it: scraps between an arm and the back come through it
        from scipy.spatial import cKDTree

        on, share = Onto(Q, T, .006)(c := P[F].mean(1))
        way, (E, _, count) = c - (share[..., None] * Q[T[on]]).sum(1), edges_of(T, len(Q))
        off, high = np.linalg.norm(way, axis=1), (way * _facing(Q, T)[T[on, 0]]).sum(1)
        lower = _under(names, B, {card.side(card.body[b], s) for b in ("forearm", "hand") if isinstance(card.body.get(b), str) for s in ("left", "right")})
        rims, across = np.isin(np.arange(len(Q)), E[count == 1]), _unit(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]))
        well = ((share * rims[T[on]]).sum(1) < .99) & ((-way * across).sum(1) > .3 * off) & (cKDTree(Q[rims]).query(c)[0] > .04) & ((W @ lower)[F].max(1) < .5)
        took = ~gone & well & (off < OVER) & (high < .005)
        gone |= (mine | unsure) & (off < OVER) & (high < .012) | took
        gone |= _scraps(P, F, gone, np.ones(len(F)), .002)
    if theirs.any():  # at the hem what is the legs' and under no cloth is theirs, and no shred of the garment's stays with them
        c, (E, _, count) = P[F].mean(1), edges_of(T, len(Q))
        rim, on, share = np.zeros(len(Q), bool), *Onto(Q, T, .006)(P[F].mean(1))
        rim[E[count == 1]] = True
        bare = (c[:, 2] < form.low + .1) & (c[:, 2] < (share * Q[T[on]][..., 2]).sum(1) - .001) & ((share * rim[T[on]]).sum(1) > .99)
        gone &= ~(bare & theirs & (_over(form.cells, form.body)(c) < FREE))
        gone |= _scraps(P, F, gone, np.ones(len(F)), .004, ~(bare & mine & ~theirs))
    spacing = float(np.median(np.linalg.norm(Q[T[:, 0]] - Q[T[:, 1]], axis=1)))
    volume = any(q.get("volume") for q in m.meta["stages"] if q["kind"] == "skin")

    def hidden(role, Q, T, w, uv=None):
        w = np.where(w < .01, 0, w)
        return _hidden(K, unseen, role, mesh_data(dict(points=Q, normals=_facing(Q, T), faces=T, uv=np.zeros((3 * len(T), 2)) if uv is None else uv, bones=np.tile(np.arange(len(names)), (len(Q), 1)), weights=w, keys=[]), names.__getitem__, mesh, volume))

    # What is under it is as it is drawn, where it is, and goes with the same bones.
    own = []

    def joins(got):
        A = got[0]
        Q, T = np.asarray(A["points"], float), np.asarray(A["corners"], np.int64).reshape(-1, 3)
        if meets := forms.joined(form, Q, T):
            own.append((Q, T, _shares_of(Mesh("", *got), names)))
        return meets

    # A hand that hangs beside a skirt swings into it with every step, and would gather it up: the skirt hangs as if that arm were not there.
    against, state, lies = set(), plain.state(), Onto(Q, T, .006)
    for hand in sorted(hands) if skirt else ():
        near = [_led_by(K.meshes[n], B, {hand}) > .5 for n in (mesh, *meshes)]
        near = np.concatenate([record._moved(K.meshes[n].own[0] if K.meshes[n].own else None, K.points(n, state, "cage")[0])[on] for n, on in zip((mesh, *meshes), near, strict=True) if on.any()] or [P[:0]])
        on, share = lies(near)
        if (np.linalg.norm((share[..., None] * Q[T[on]]).sum(1) - near, axis=1) < AGAINST).any():
            against.add(hand)
    if against:
        against |= {card.side(card.body["forearm"], side) for side in ("left", "right") if isinstance(card.body.get("forearm"), str) and card.side(card.body["hand"], side) in against}
        forms.without(form, P, W @ _under(names, B, against) > .5)
    meets = _beside(plain, mesh, meshes, Q, _facing(Q, T), _sampled(Q, T, spacing), spacing, hands, unseen, joins=joins, but=against)
    V, G = forms.skin(form.cells, form.body, 1.8)
    e = even(V, G, max(.8 * spacing, .01), rounds=2)
    left = F[~gone]
    own += [(P, left, W), (*under, _shares_of(U, names))]
    start = np.cumsum([0, *(len(q) for q, *_ in own)])
    R, RT, Rw = np.concatenate([q for q, *_ in own]), np.concatenate([t + a for (_, t, _), a in zip(own, start)]), np.concatenate([w for *_, w in own])
    on, share = Onto(R, RT, .006)(e.points)
    w, M = (share[..., None] * Rw[RT[on]]).sum(1), forms.neighbours(e.faces, len(e.points))
    for _ in range(4):
        w = .5 * w + .5 * (M @ w)
    # The figure's own skin is coarse and bends a little otherwise than what stands for it: under the cloth it lies a little deeper than that, which nobody sees.
    N = _facing(e.points, e.faces)
    on, share = Onto(e.points, e.faces, .006)(P)
    out = _unit((share[..., None] * N[e.faces[on]]).sum(1))
    high = ((P - (share[..., None] * e.points[e.faces[on]]).sum(1)) * out).sum(1)
    if skirt:
        far = np.clip((P[:, 2] - form.low) / .06, 0, 1) * np.clip((form.high - P[:, 2]) / .03, 0, 1) * (W @ arms < .5)
        far[np.unique(F[open_])] = 0
    else:
        on, share = Onto(g.points, g.faces, .006)(P)
        way = P - (share[..., None] * g.points[g.faces[on]]).sum(1)
        far = (np.linalg.norm(way, axis=1) < .1) & ((way * _facing(g.points, g.faces)[g.faces[on, 0]]).sum(1) < 0)
    drawn_in = -(np.clip(high + UNDER_IT, 0, .04) * far)[:, None] * out
    # And where the figure has nothing under it, what a glance under the hem would find missing: what lies next to that goes on, by its colour.
    fills = None
    if len(left):
        from scipy.spatial import cKDTree

        c = e.points[e.faces].mean(1)
        on, share = Onto(P, left, .006)(c)
        bare = np.linalg.norm((share[..., None] * P[left[on]]).sum(1) - c, axis=1) > .015
        if skirt:
            lower = (P[left][..., 2].mean(1) < form.high) & ((W @ np.isin(names, list(legs)))[left].max(1) > .5)
            lower = lower & form.limbs[~gone] if (lower & form.limbs[~gone]).any() else lower
            some = (c[:, 2] > form.low - .1) & (c[:, 2] < form.high) & ((w @ arms)[e.faces].max(1) < .1)
            high = c[:, 2] > levels.hip - .1  # above the thighs in the garment's own, as if it had an underskirt
            of_ = [(~high, left[lower], uv[~gone][lower]), (high, F[form.wall & gone], uv[form.wall & gone])] if lower.any() else []
        else:
            on, share = Onto(g.points, g.faces, .006)(c)
            way = c - (share[..., None] * g.points[g.faces[on]]).sum(1)
            E, _, count = edges_of(g.faces, len(g.points))
            rim = np.isin(np.arange(len(g.points)), E[count == 1])
            some = (np.linalg.norm(way, axis=1) < 1.5 * OVER) & ((way * _facing(g.points, g.faces)[g.faces[on, 0]]).sum(1) < 0) & ((way * N[e.faces].mean(1)).sum(1) < 0) & ((share * rim[g.faces[on]]).sum(1) < .99 + (np.linalg.norm(way, axis=1) < .5 * FREE))
            if took.any():  # and all that has been taken for that
                some |= cKDTree(P[F[took]].mean(1)).query(c)[0] < .025
            of_ = [(np.ones(len(c), bool), F[looks_so], uv[looks_so])] if looks_so.any() else []
        if of_ and (bare & some).any():
            some &= cKDTree(c[bare & some]).query(c)[0] < .05  # as far as it goes in under what is there
            T_, corner = e.faces[some], np.zeros((int(some.sum()), 3, 2))
            for on, its, whose in of_:
                if (on := on[some]).any():
                    by, _ = Onto(P, its, .006)(c[some][on])
                    share = nearest_on(e.points[T_[on]], *(P[its[by]][:, None, k] for k in range(3)))
                    corner[on] = (share[..., None] * whose[by][:, None]).sum(2)
            used, T_ = np.unique(T_, return_inverse=True)
            T_ = T_.reshape(-1, 3)
            fills = hidden(f"cloth: skin under {name}", (e.points - 1.5 * UNDER_IT * N)[used], T_, w[used], corner.reshape(-1, 2))
    return g, ~gone, hidden(f"cloth: {name}, as its guide", Q, T, held), [(hidden(f"cloth: under {name}", e.points, e.faces, w), None, 0), *meets], draft, drawn_in, fills


def put_on(node, worn: Worn, bent, says: dict, solids=()) -> None:
    """Has the points of a surface be the garment's, worked out. `bent(skin, triangles, levels)` gives a surface that the rig bends and nobody sees;
    `solids` are the script's own that go with its bones."""
    from palladion import expr as X
    from palladion.core import bakes, shapes
    from palladion.three_d.cloth import HEMS, Fabric, _hemmed, _nodes

    bakes.made = True
    g, of = worn.cloth, says.get("of", "cotton")
    fabric = of if isinstance(of, Fabric) else Fabric(of)
    held = shapes.constant(g.drawn, g.drawn_faces, normals="smooth", crease=None, uvs=g.uv, colors=None)
    order = shapes.constant(g.points, g.faces, normals="smooth", crease=None, uvs=None, colors=None)
    still = dict(place=g.drawn, velocity=np.zeros_like(g.drawn), names=[], values=[])
    node.shape, node.sample_time = shapes.Shape(held, shapes.write_blocks([still], held, 1., exact=False), 1, True, ()), X.time()
    node.mesh = g.drawn[held.numbers][held.vertices].reshape(-1), held.indices.reshape(-1).astype(np.uint32), np.zeros(0)
    node.uvs = held.uvs.reshape(-1).astype(float)
    hem = says.get("hem")
    hem = min(HEMS.get(fabric.name, 0), np.sqrt(g.area) / 16) if hem is None else float(hem)
    guide = bent(*worn.guide)
    pins = [bakes.Pin(g.held, guide, on=bakes.On(g.among, g.shares, g.far), type_name="Pin")] if len(g.held) else []
    settle = says.get("settle")
    node.cloth = bakes.Cloth(g.flat, g.points, fabric.numbers, float(says.get("inertia", 1)), 1.5 if settle is None else float(settle), layers=_hemmed(g.points, g.faces, hem, g.sewn), pins=pins,
                             touches=(*(bent(*m) for m in worn.meets), *solids, *(_nodes(says.get("touches")) or ())), draft=worn.draft, faces=g.faces, area=g.area, apart=True, from_rest=True, over=bakes.Over(g.on, g.over, order))
