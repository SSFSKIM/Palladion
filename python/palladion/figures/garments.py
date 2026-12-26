"""A figure's own clothes as cloth: which of its faces they are, what they are sewn to, and what they meet.

A garment is a mesh of the figure's, or some faces of the one skin that the whole figure is. It keeps its node and its look; what the rig makes of
it goes on unseen beside it, and the cloth hangs from that where it lies close to the body and is free where it doesn't. All is found where the
figure stands at rest, for that is how its clothes were made to fit."""

from __future__ import annotations

import contextlib
import hashlib
from dataclasses import dataclass, replace

import numpy as np

from palladion.three_d.even import Onto, edges_of, even, finer, laid_flat, pieces, sewn_up, stands_over

from . import record
from .files import UNDER as BODY
from .files import _finer, mesh_data

LEGS = "cloth: legs"
#: How far from the body a garment at rest is held by it, and from where on it is free, in metres.
CLOSE, FREE = .008, .03
#: How far its lining may lie from a garment's outside.
THICK = .025
#: m2 of a skin made by a machine that hang on nothing and aren't drawn.
CRUMB = .002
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


def _seen(line: np.ndarray) -> np.ndarray:
    """Which of a level's lines, with the inside to their left, are seen from somewhere outside at that level."""
    mid, way = line.mean(1), _unit(line[:, 1] - line[:, 0])
    out = np.stack([way[:, 1], -way[:, 0]], 1)
    a, d = line[:, 0], line[:, 1] - line[:, 0]
    seen = np.zeros(len(line), bool)
    for turn in np.radians((0, 25, -25, 50, -50)):
        c, s = np.cos(turn), np.sin(turn)
        go = out @ np.array([[c, s], [-s, c]])
        to = a[None] - (mid + 1e-4 * out)[:, None]
        det = go[:, None, 0] * d[None, :, 1] - go[:, None, 1] * d[None, :, 0]
        det = np.where(np.abs(det) < 1e-12, 1e-12, det)
        t = (to[..., 0] * d[None, :, 1] - to[..., 1] * d[None, :, 0]) / det
        u = (to[..., 0] * go[:, None, 1] - to[..., 1] * go[:, None, 0]) / det
        seen |= ~((t > 0) & (u >= 0) & (u <= 1)).any(1)
    return seen


def _about(line: np.ndarray) -> float:
    """The area that a string about a level's lines would have."""
    from scipy.spatial import ConvexHull

    return float(ConvexHull(line.reshape(-1, 2)).volume)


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
    # Towards its hem a skirt that has a thickness is two walls, joined where it is slit, and none of them goes round the legs. It is what is seen from outside there,
    # down to where only shoes are left.
    whole = _about(lines[hem])
    for z in np.arange(hem - step, min(P[:, 2].min(), ankle) + step, -step):
        hit, line, _ = _level(P, F, of, z)
        if len(hit) < 3 or _about(line) < .6 * whole:
            break
        seen = _seen(line)
        label[hit] = 0
        np.add.at(label, (hit, np.where(seen, 0, 1)), 1)
        hem, lines[z] = z, line[seen]
    over = levels[levels >= max(hip - .02, hem)]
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
    for _ in range(4):  # and what stands alone among others goes with them
        votes = np.zeros((len(F), 3))
        ask = (kind[b] >= 0) & within[a]
        np.add.at(votes, (a[ask], kind[b[ask]]), 1)
        most = votes.argmax(1)
        kind = np.where(votes.max(1) >= 2, most, kind)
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
    # Small places left out in the midst of it are of it.
    apart = np.zeros(len(E), bool)
    apart[of[cloth].reshape(-1)] = True
    left = pieces(F, of, apart)
    size = np.bincount(left, np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1) / 2)
    cloth |= (size[left] < .003) & within & (middle[:, 2] > hem + 2 * step)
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


def stand_ins(card, legs, of: Skirt, tall: float) -> tuple[dict, dict]:
    """Round legs and hips under a skirt, no wider than it lets them be at rest: a mesh as a file has one, which nobody sees."""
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
    m = dict(points=P, normals=_unit(N), faces=F, uv=np.zeros((3 * len(F), 2)), bones=np.tile(np.arange(5), (len(P), 1)), weights=W, keys=[])
    return mesh_data(m, lambda b: held[b], LEGS)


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


def garment(P: np.ndarray, F: np.ndarray, lining: np.ndarray, uv: np.ndarray, spacing: float, body: tuple[np.ndarray, np.ndarray, np.ndarray] | None, waist: np.ndarray | None = None, made: Made | None = None) -> Garment:
    """`P`, `F`: the guide at rest and those of its triangles that are the garment's outside, `lining` those that are its inside; `uv` a corner of both.
    `body`: what it lies on at rest, its points, its triangles and which of these hold it where it is close. `waist`: edges of the guide along which it is
    sewn to the rest of the skin that it is cut out of. `made`: what is drawn of it, where that isn't the guide itself."""
    from scipy.spatial import cKDTree

    e = even(P, sewn_up(P, F), spacing)
    flat = laid_flat(e.points, e.faces, np.tile((0., 0., -1.), (len(e.faces), 1)))
    E, _, count = edges_of(e.faces, len(e.points))
    rim = E[count == 1]
    far = np.full(len(e.points), np.inf)
    sewn = np.zeros(len(rim), bool)
    if waist is not None and len(waist):
        off = _off_line(P[waist], e.points, spacing)
        at = off < .5 * spacing
        far[at] = 0
        sewn = at[rim].all(1)
        near = ~at & (off < 5 * spacing)
        far[near] = .5 * off[near]
    if body is not None:
        Q, T, holds = body
        by, share = Onto(Q, T, .01)(e.points)
        off = np.linalg.norm((share[..., None] * Q[T[by]]).sum(1) - e.points, axis=1)
        close = (off < FREE) & holds[by]
        far[close] = np.minimum(far[close], np.maximum(off[close] - CLOSE, 0) * FREE / (FREE - CLOSE))
    # A piece that nothing holds, where others are held, a scrap or a panel that hung on a leg's skin, would fall to the ground: it goes with its bones.
    of = sewn_up(e.points, e.faces)
    piece = np.zeros(len(e.points), int)
    piece[e.faces] = pieces(of, edges_of(of, len(e.points))[1], np.zeros(3 * len(of), bool))[:, None]
    loose = np.bincount(piece, np.isfinite(far)) == 0
    if not loose.all():
        far[loose[piece]] = 0
    held, guide = np.flatnonzero(np.isfinite(far)), F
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
    # A lining lies on the wall. What else there is under it, as a skin made by a machine has, a lid at the hem, a wall between the legs, would be drawn in shreds: it is left out.
    lies = np.zeros(len(P), bool)
    lies[used] = (beside < .003) & (np.abs(over[:, 2]) < THICK)
    drawn = np.append(np.ones(len(F), bool), np.ones(len(lining), bool) if made is not None else lies[lining].all(1))
    wall = np.zeros(len(P), bool)
    wall[F.reshape(-1)] = True
    lost = wall[used] & ~lies[used]  # and a fold of the wall itself that no even mesh of so few points has lies flat on it
    if lost.any():
        by, share = Onto(e.points, e.faces, .5 * spacing)(P[used][lost])
        on[lost], over[lost] = e.faces[by], np.concatenate([share[:, 1:], np.zeros((len(share), 1))], 1)
    # Nor are crumbs of a skin that hang on nothing.
    hung = sewn_up(P, all_[drawn])
    crumb = pieces(hung, edges_of(hung, len(P))[1], np.zeros(3 * len(all_), bool))
    size = np.bincount(crumb, np.linalg.norm(np.cross(P[all_[drawn, 1]] - P[all_[drawn, 0]], P[all_[drawn, 2]] - P[all_[drawn, 0]]), axis=1) / 2)
    drawn[drawn] = size[crumb] > min(CRUMB, .5 * size.max())
    some = np.unique(all_[drawn])
    at = np.searchsorted(used, some)
    on, over, D, drawn_faces, uv = on[at], over[at], P[some], np.searchsorted(some, all_[drawn]), uv[drawn]
    return Garment(e.points, e.faces, flat, held, guide[e.on[held]], e.share[held], far[held], rim[sewn], _area(e.points, e.faces), D, drawn_faces, uv, on, over)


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


def _off_line(ends: np.ndarray, p: np.ndarray, spacing: float) -> np.ndarray:
    """How far points are from some short lines, n x 2 x 3."""
    from scipy.spatial import cKDTree

    x, y = ends[:, 0], ends[:, 1]
    k = min(64, max(2, int(np.ceil(np.linalg.norm(y - x, axis=1).max() / (.3 * spacing)))))
    t = (np.arange(k + 1) / k)[:, None, None]
    return cKDTree((x + t * (y - x)).reshape(-1, 3)).query(p)[0]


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
    if whole:
        guide = _hidden(K, unseen, f"cloth: {mesh}, as its guide", _bared(file, mesh))
        P, F, uv = _as_it_stands(file, guide, levels)
        made = _as_made(file, mesh, levels)
        cut, keep, waist = np.ones(len(F), bool), None, None
        gone = ~cut
        guide = guide, None, levels
        rest = np.zeros((0, 3), int)
    else:
        if levels:
            raise NotImplementedError(f"the garment {name!r} of {plain.name!r} is a part of {mesh!r}, whose faces are divided: make it a mesh of its own")
        s, made = skin_of(file, mesh), None
        P, F, uv = s.rest, _faces(s.mesh[0]), _corner_uv(s.mesh[0])
        S = sewn_up(P, F)  # what hangs together, whatever is shaded sharp
        stands, head, named = legs_of(card, B), card.body.get("head"), m.meta.get("parts")
        neck = float(np.asarray(B[head[0][0]]["rest"], float)[2, 3]) if head else float(P[:, 2].max())
        found = None if stands is None or part is not None and BODY in K.unseen else skirt(P, S, stands, neck)
        if part is not None:
            if not named or not {part} <= set(named):
                raise KeyError(f"the garment {name!r} of {plain.name!r}: {mesh!r} has no part {part!r}; it has {', '.join(named or ('none',))}")
            face = np.repeat(np.arange(len(m.face_sizes)), m.face_sizes)[_fans(m.face_sizes)[:, 0]]
            of = np.asarray(m.part)[face]
            cut, gone = of == named.index(part), of == (named.index("inside") if "inside" in named else -1)
            if found is not None:  # legs under it, where it is what goes round them
                across = np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1)
                found = found if across[found.cloth & cut].sum() > .5 * across[found.cloth].sum() else None
        else:
            if found is None:
                raise ValueError(f"{plain.name!r} wears no skirt or gown: nothing of {mesh!r} goes round both its legs at once")
            cut, gone = found.cloth.copy(), found.gone.copy()
            # What lies on it and goes with its bones all the same was missed: of the wall where it faces as that does, else of what is under it.
            Q, T = P[F], F[cut]
            left = np.flatnonzero(~cut & ~gone & (Q[..., 2].min(1) > found.hem + .05) & (Q[..., 2].max(1) < found.waist - .04))
            if len(left):
                by, share = Onto(P, T, .01)(Q[left].mean(1))
                ways = np.cross(Q[:, 1] - Q[:, 0], Q[:, 2] - Q[:, 0])
                on = np.linalg.norm((share[..., None] * P[T[by]]).sum(1) - Q[left].mean(1), axis=1) < THICK
                same = (ways[left] * ways[cut][by]).sum(1) > 0
                cut[left[on & same]] = True
                gone[left[on & ~same]] = True
            whole_ = pieces(S[cut], edges_of(S[cut], len(P))[1], np.zeros(3 * len(F), bool))
            size = np.bincount(whole_, np.linalg.norm(np.cross(P[F[cut, 1]] - P[F[cut, 0]], P[F[cut, 2]] - P[F[cut, 0]]), axis=1))
            lone = np.flatnonzero(cut)[(size < .05 * size.max())[whole_]]
            cut[lone], gone[lone] = False, True
            left = ~cut & ~gone  # shreds of it that no level met would stay in the air, led by their bones
            shred = pieces(S[left], edges_of(S[left], len(P))[1], np.zeros(3 * len(F), bool))
            size = np.bincount(shred, np.linalg.norm(np.cross(P[F[left, 1]] - P[F[left, 0]], P[F[left, 2]] - P[F[left, 0]]), axis=1) / 2)
            hangs = np.zeros(len(P), bool)
            hangs[S[cut].reshape(-1)] = True
            gone[left] = (size < 3 * CRUMB)[shred] & (np.bincount(shred, hangs[S[left]].any(1)) > 0)[shred]
        E, of_, _ = edges_of(S, len(P))
        inside, outside = np.zeros(len(E), bool), np.zeros(len(E), bool)
        inside[of_[cut]], outside[of_[~cut & ~gone]] = True, True
        waist, rest = E[inside & outside], F[~cut & ~gone]
        if part is None:
            waist = waist[P[waist][..., 2].mean(1) > found.waist - .03]
        else:  # legs never hold it, though it ends at a shoe, and nor does other cloth, which goes its own way
            other = np.isin(of, [named.index(n) for n in beside if n in named])
            next_ = np.zeros(len(E), bool)
            next_[of_[other]] = True
            waist = E[inside & outside & ~next_]
            waist = waist[_led_by(m, B, legs)[waist].max(1) < .5]
        # What stays goes on for a little way under the cloth, so that nothing is seen between the two.
        below = cut & (_off_line(P[waist], P[F].mean(1), .01) < .012) if len(waist) else ~cut & False
        keep, guide = ~cut & ~gone | below, (mesh, cut_out(s, cut), 0)
    spacing, draft = spaced(_area(P, F[cut]))
    meets, holds = [], []
    near = P[np.unique(F[cut])]
    wall = finer(P, F[cut], uv[cut], 1.5 * spacing)
    wall = wall[0][np.unique(wall[1])]
    wall = wall[np.unique(np.floor(wall / (.7 * spacing)).astype(np.int64), axis=0, return_index=True)[1]]  # about as closely as the cloth's points will lie on it
    from scipy.spatial import cKDTree

    to = cKDTree(near)
    if not whole:
        far = np.ones(len(rest), bool) if not len(waist) else _off_line(P[waist], P[rest].mean(1), .01) > .03
        if BODY in K.unseen:  # there is a body under the clothes: of the skin over it only what stands free of them is met, a shoe, a bare arm
            far &= to.query(P[rest].mean(1))[0] > .05
        if far.any():
            mine = np.zeros(len(F), bool)
            mine[np.flatnonzero(~cut & ~gone)[far]] = True
            if (beside := _met(file, mesh, max(spacing, .012), mine, (B, hands))) is not None:
                meets.append((_hidden(K, unseen, f"cloth: {mesh} beside {name}", _given_way(beside, wall)), None, 0))
        if BODY in K.unseen:
            meets.append((n := _hidden(K, unseen, f"{BODY} under {name}", _given_way(_met(file, BODY, max(spacing, .008), but=(B, hands)), wall)), None, 0))
            U = K.unseen[n]
            holds.append((U.points, U.corners.reshape(-1, 3), _led_by(U, B, legs)))
        elif found is not None:
            meets.append((_hidden(K, unseen, LEGS, _given_way(stand_ins(card, stands, found, float(plain.size[1][2] - plain.size[0][2])), wall)), None, 0))
    normal = np.zeros_like(P)
    for k in range(3):
        np.add.at(normal, F[cut][:, k], np.cross(P[F[cut][:, 1]] - P[F[cut][:, 0]], P[F[cut][:, 2]] - P[F[cut][:, 0]]))
    normal = _unit(normal[np.unique(F[cut])])
    for other in (*meshes, *file.apart):
        o = K.meshes[other]
        if other == mesh or other in card.clear or other in card.inside or file.looks.get(other, {}).get("alpha"):
            continue
        some = o.points if o.own is None else record._moved(o.own[0], o.points)
        off, at = to.query(some)
        if off.min() > .2:
            continue
        close = off < .04
        if close.any():
            outside = ((some[close] - near[at[close]]) * normal[at[close]]).sum(1)
            if np.median(outside) > 0:
                continue  # it lies over the garment
        if (got := _met(file, other, max(spacing, .008), but=(B, hands))) is None:
            continue
        got = _given_way(got, wall)
        # Those that are apart are met as the scene's own solids that they are.
        n = _hidden(K, unseen if (its := other not in file.apart) else {}, f"cloth: {other}", got)
        if its:
            meets.append((n, None, 0))
        if whole and close.any():
            Q, T, _ = _as_it_stands(file, n, 0)
            holds.append((Q, T, _led_by(K.unseen[n], B, legs)))
    for hand in sorted(hands):
        if (got := _mitten(plain, hand, dict.fromkeys((mesh, *meshes)), max(.6 * spacing, .008))) is not None:
            meets.append((_hidden(K, unseen, f"cloth: {hand}, as a mitten", _given_way(got, wall)), None, 0))
    body = None
    if holds:
        start = np.cumsum([0, *(len(q) for q, *_ in holds)])
        held = [by[T].max(1) < .5 for _, T, by in holds]
        body = np.concatenate([q for q, *_ in holds]), np.concatenate([T + a for (_, T, _), a in zip(holds, start)]), np.concatenate(held)
    g = garment(P, F[cut], F[gone], np.concatenate([uv[cut], uv[gone]]), spacing, body, waist, made)
    if len(g.held):
        at, _, _ = _as_it_stands(file, guide[0], levels, plain.state())
        g = let_go(g, (g.shares[..., None] * at[g.among]).sum(1))
    return Worn(name, mesh, keep, g, guide, meets, unseen, draft)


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
