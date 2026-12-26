"""A figure's own clothes as cloth: which of its faces they are, what they are sewn to, and what they meet.

A garment is a mesh of the figure's, or some faces of the one skin that the whole figure is. It keeps its node and its look; what the rig makes of
it goes on unseen beside it, and the cloth hangs from that where it lies close to the body and is free where it doesn't. All is found where the
figure stands at rest, for that is how its clothes were made to fit."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from palladion.three_d.even import Onto, edges_of, even, laid_flat, over_corners, pieces

from . import record
from .files import mesh_data
from .skins import Mesh

LEGS = "cloth: legs"
#: How far from the body a garment at rest is held by it, and from where on it is free, in metres.
CLOSE, FREE = .008, .03
#: How wide a leg is, half through, by the way from the hip (0) over the knee (1) to the ankle (2), for one who is 1.65 m tall; and the hips, across and through.
_LEG = ((0, .25, .6, 1, 1.3, 1.7, 2), (.082, .080, .066, .053, .054, .040, .036))
_HIPS = (.155, .105)
_GAP = .012


def _unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-300)


@dataclass
class Skirt:
    """Faces of a skin: `cloth` its outer wall, `gone` what closes the skin under it. `lines`: by height, the wall's line there (n x 2 x 2)."""

    cloth: np.ndarray
    gone: np.ndarray
    hem: float
    waist: float
    lines: dict


def _level(P: np.ndarray, F: np.ndarray, of: np.ndarray, z: float):
    """Where a level cuts the skin: the triangles, a line across each that has the inside to its left as seen from above, and which hang together."""
    above = P[F][..., 2] > z
    hit = np.flatnonzero(above.any(1) & ~above.all(1))
    if not len(hit):
        return hit, np.zeros((0, 2, 2)), hit
    a = above[hit]
    lone = np.where(a.sum(1) == 1, a.argmax(1), (~a).argmax(1))
    q = P[F[hit]]
    rows = np.arange(len(hit))

    def at(j, k):
        x, y = q[rows, j], q[rows, k]
        t = (z - x[:, 2]) / (y[:, 2] - x[:, 2])
        return (x + t[:, None] * (y - x))[:, :2]

    line = np.stack([at(lone, (lone + 1) % 3), at(lone, (lone + 2) % 3)], 1)
    way = line[:, 1] - line[:, 0]
    out = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])[:, :2]
    wrong = way[:, 1] * out[:, 0] - way[:, 0] * out[:, 1] < 0
    line[wrong] = line[wrong][:, ::-1]
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    e = np.concatenate([of[hit, lone], of[hit, (lone + 2) % 3]])
    number, e = np.unique(e, return_inverse=True)
    f = np.tile(rows, 2)
    n = len(hit)
    whose = connected_components(coo_matrix((np.ones(len(e)), (f, n + e)), (n + len(number),) * 2), directed=False)[1][:n]
    return hit, line, np.unique(whose, return_inverse=True)[1]


def _round(line: np.ndarray, whose: np.ndarray, p: np.ndarray) -> np.ndarray:
    """How often each of the lines goes round a place, to its left above 0."""
    a, b = line[:, 0] - p, line[:, 1] - p
    return np.bincount(whose, np.arctan2(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0], (a * b).sum(1))) / (2 * np.pi)


def skirt(P: np.ndarray, F: np.ndarray, legs: tuple[np.ndarray, np.ndarray], neck: float, step: float = .006) -> Skirt | None:
    """What of a skin goes round both legs at once: `legs` are each a hip, a knee and an ankle at rest. None where each leg is by itself."""
    hip, ankle = min(legs[0][0, 2], legs[1][0, 2]), max(legs[0][2, 2], legs[1][2, 2])
    of = edges_of(F, len(P))[1]
    label = np.zeros((len(F), 3))  # votes: the wall, what closes it, anything else
    girth, lines = {}, {}
    top = hip + .55 * (neck - hip)
    for z in np.arange(ankle, top, step):
        places = [np.array([np.interp(z, leg[::-1, 2], leg[::-1, k]) for k in range(2)]) for leg in legs]
        hit, line, whose = _level(P, F, of, z)
        if not len(hit):
            continue
        turns = np.stack([_round(line, whose, p) for p in places], 1)
        area = np.bincount(whose, (line[:, 0, 0] * line[:, 1, 1] - line[:, 0, 1] * line[:, 1, 0]) / 2)
        wall, lid = (turns > .5).all(1), area < 0
        kind = np.where(wall, 0, np.where(lid, 1, 2))
        np.add.at(label, (hit, kind[whose]), 1)
        if wall.any():
            mine = wall[whose]
            girth[z], lines[z] = float(np.linalg.norm(line[mine, 1] - line[mine, 0], axis=1).sum()), line[mine]
    levels = np.array(sorted(girth))
    below = levels[levels < hip]
    if not len(below):
        return None
    gaps = np.flatnonzero(np.diff(levels[levels < hip + step]) > 2.5 * step)
    hem = levels[gaps[-1] + 1] if len(gaps) else levels[0]
    if hip - hem < .18 * (hip - ankle):  # where trousers part
        return None
    over = levels[(levels >= hip - .02) & (levels >= hem)]
    waist = float(over[np.argmin([girth[z] for z in over])])
    middle = P[F].mean(1)
    kind = np.where(label.any(1), label.argmax(1), -1)
    within = (middle[:, 2] > hem - 2 * step) & (middle[:, 2] < waist)
    # What no level met goes with its neighbours.
    face = np.repeat(np.arange(len(F)), 3)
    order = np.argsort(of.reshape(-1), kind="stable")
    e, f = of.reshape(-1)[order], face[order]
    same = np.flatnonzero(e[1:] == e[:-1])
    a, b = np.concatenate([f[same], f[same + 1]]), np.concatenate([f[same + 1], f[same]])
    for _ in range(200):
        todo = (kind < 0) & within
        votes = np.zeros((len(F), 3))
        ask = todo[a] & (kind[b] >= 0)
        if not ask.any():
            break
        np.add.at(votes, (a[ask], kind[b[ask]]), 1)
        got = votes.any(1)
        kind[got] = votes[got].argmax(1)
    normal = _unit(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]))
    lid = within & (middle[:, 2] < hem + .03) & (normal[:, 2] < -.75) & (kind != 2)
    cloth = within & (kind == 0) & ~lid
    if not cloth.any():
        return None
    E, of, count = edges_of(F, len(P))
    apart = np.zeros(len(E), bool)
    apart[of[~cloth].reshape(-1)] = True
    whole = pieces(F, of, apart)
    big = np.bincount(whole[cloth], np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1)[cloth]).argmax()
    cloth &= whole == big
    return Skirt(cloth, within & (lid | (kind == 1)), float(hem), waist, {z: q for z, q in lines.items() if hem <= z <= waist + .1})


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


def _room(line: np.ndarray, p: np.ndarray, way: np.ndarray) -> np.ndarray:
    """How far it is from a place to a line about it, in some directions."""
    a, b = line[:, 0] - p, line[:, 1] - p
    d = b - a
    det = way[:, None, 0] * -d[:, 1] + way[:, None, 1] * d[:, 0]
    det = np.where(np.abs(det) < 1e-12, 1e-12, det)
    t = (a[:, 0] * -d[:, 1] + a[:, 1] * d[:, 0]) / det
    s = (way[:, None, 0] * a[:, 1] - way[:, None, 1] * a[:, 0]) / det
    return np.where((s >= 0) & (s <= 1) & (t > 0), t, np.inf).min(1)


def stand_ins(skins, card, bones, legs, of: Skirt, tall: float) -> str:
    """Round legs and hips under a skirt, no wider than it lets them be at rest: a skin that the rig bends, which nobody sees."""
    n, by = 24, tall / 1.65
    angle = 2 * np.pi * np.arange(n) / n
    way = np.stack([np.cos(angle), np.sin(angle)], 1)
    levels = np.array(sorted(of.lines))
    held = [card.body["hips"], *(card.side(card.body[b], s) for s in ("left", "right") for b in ("leg", "shin"))]
    parts, shares = [], []

    def ring(z, p, wide, deep):
        r = wide * deep / np.hypot(deep * way[:, 0], wide * way[:, 1])
        if len(levels) and levels[0] - .02 <= z <= levels[-1] + .02:
            r = np.minimum(r, np.maximum(.9 * _room(of.lines[levels[np.abs(levels - z).argmin()]], p, way) - _GAP, .015))
        r = np.minimum(r, np.stack([np.roll(r, k) for k in (-2, -1, 1, 2)]).min(0) * 1.15)
        return np.concatenate([p + r[:, None] * way, np.full((n, 1), z)], 1)

    hip = (legs[0][0] + legs[1][0]) / 2
    top = max(of.waist, hip[2] + .04)
    for k, z in enumerate(zs := np.linspace(hip[2] - .07 * by, top, 14)):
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
    m = dict(points=P, normals=_unit(N), faces=F, uv=np.zeros((len(F), 3, 2)), bones=np.tile(np.arange(5), (len(P), 1)), weights=W, keys=[])
    A, meta = mesh_data(m, lambda b: held[b], LEGS)
    mesh = Mesh(LEGS, A, meta)
    skins._bind(mesh)
    skins.meshes[LEGS] = mesh
    return LEGS


def legs_of(card, bones) -> tuple[np.ndarray, np.ndarray] | None:
    """The hip, the knee and the ankle of both legs at rest, the left first."""
    if not {"leg", "shin", "foot", "hips"} <= set(card.body):
        return None
    return tuple(np.stack([np.asarray(bones[card.side(card.body[b], s)]["rest"], float)[:3, 3] for b in ("leg", "shin", "foot")]) for s in ("left", "right"))


# -- a garment, ready to be worked out ---------------------------------------------------------------------
@dataclass
class Garment:
    points: np.ndarray  # n x 3, at rest in the figure's space
    faces: np.ndarray
    uv: np.ndarray  # a corner
    flat: np.ndarray  # a corner, each triangle by itself
    held: np.ndarray  # points of it that the guide holds
    among: np.ndarray  # and of each three of the guide's
    shares: np.ndarray
    far: np.ndarray
    sewn: np.ndarray  # rims that are no hem: edges
    area: float


def _corner_uv(mesh: dict) -> np.ndarray:
    return np.asarray(mesh["Uvs"], float).reshape(-1, 2)[np.asarray(mesh["Indices"]).reshape(-1, 3)]


def _faces(mesh: dict) -> np.ndarray:
    return np.asarray(mesh["Vertices"], np.int64)[np.asarray(mesh["Indices"], np.int64).reshape(-1, 3)]


def garment(P: np.ndarray, F: np.ndarray, uv: np.ndarray, spacing: float, body: tuple[np.ndarray, np.ndarray] | None, waist: np.ndarray | None = None) -> Garment:
    """`P`, `F`: the guide at rest and those of its triangles that are the garment; `uv` a corner of these. `body`: what it lies on at rest, by which
    it is held where it is close. `waist`: edges of the guide along which it is sewn to the rest of the skin that it is cut out of."""
    n = len(P)
    order = np.unique(np.concatenate([np.sort(np.stack([F[:, k], F[:, (k + 1) % 3]], 1), 1) for k in range(3)]), axis=0)
    # Where the picture's coordinates break off, a line has to stay.
    a, b = F, np.roll(F, -1, 1)
    flip = a > b
    key = np.where(flip, b, a) * n + np.where(flip, a, b)
    ua, ub = uv, np.roll(uv, -1, 1)
    ends = np.where(flip[..., None], np.concatenate([ub, ua], -1), np.concatenate([ua, ub], -1)).reshape(-1, 4)
    keys, of = np.unique(key.reshape(-1), return_inverse=True)
    low, high = np.full((len(keys), 4), np.inf), np.full((len(keys), 4), -np.inf)
    np.minimum.at(low, of, ends), np.maximum.at(high, of, ends)
    seams = order[(high - low).max(1) > 1e-5] if len(order) else order
    e = even(P, F, spacing, seams)
    corner = over_corners(e, P, F, uv, spacing)
    flat = laid_flat(e.points, e.faces, np.tile((0., 0., -1.), (len(e.faces), 1)))
    E, _, count = edges_of(e.faces, len(e.points))
    rim = E[count == 1]
    far = np.full(len(e.points), np.inf)
    sewn = np.zeros(len(rim), bool)
    if waist is not None and len(waist):
        from scipy.spatial import cKDTree

        x, y = P[waist[:, 0]], P[waist[:, 1]]
        k = max(2, int(np.ceil(np.linalg.norm(y - x, axis=1).max() / (.3 * spacing))))
        t = (np.arange(k + 1) / k)[:, None, None]
        off = cKDTree((x + t * (y - x)).reshape(-1, 3)).query(e.points)[0]
        far[off < .5 * spacing] = 0
        sewn = (off[rim] < .5 * spacing).all(1)
        near = (off >= .5 * spacing) & (off < 5 * spacing)
        far[near] = np.minimum(far[near], .5 * off[near])
    if body is not None:
        on, share = Onto(*body, .01)(e.points)
        off = np.linalg.norm((share[..., None] * body[0][body[1][on]]).sum(1) - e.points, axis=1)
        close = off < FREE
        far[close] = np.minimum(far[close], np.maximum(off[close] - CLOSE, 0) * FREE / (FREE - CLOSE))
    held = np.flatnonzero(np.isfinite(far))
    area = float(np.linalg.norm(np.cross(e.points[e.faces[:, 1]] - e.points[e.faces[:, 0]], e.points[e.faces[:, 2]] - e.points[e.faces[:, 0]]), axis=1).sum() / 2)
    return Garment(e.points, e.faces, corner, flat, held, F[e.on[held]], e.share[held], far[held], rim[sewn], area)


def cut_out(s: record.Skin, keep: np.ndarray) -> bytes:
    """The bytes of a skin's mesh with some of its triangles alone."""
    m = dict(s.mesh[0])
    m["Indices"] = np.asarray(m["Indices"]).reshape(-1, 3)[keep]
    return record.mesh_bytes(m)
