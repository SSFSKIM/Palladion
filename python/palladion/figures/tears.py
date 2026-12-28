"""Tears: what wells up along the lower lids of a solid figure and runs down its cheeks.

One number for each eye says how far they are, `tearsLeft`, `tearsRight`, or `tears` for both: at .2 the eyes are full, at 1 a tear of each has run from under its lid down beside the nose to the jaw and left its way wet, at 2 a second
one. It is a control of the face like any other, so a line of a pose has them come, stand still halfway and come again, and a frame anywhere in a film knows them without those before it.

They are a skin of their own over that of the face (`lay`), as thin as nothing: a rim along each lower lid and a strip down each cheek that lie just under the face's own faces, each point bound to the triangle that it is in, by that one's
bones and shape keys, so a smile and a blink take them along. What is wet is raised out of it, a hump across the strip whose foot stays under the skin, so it is as broad as it is high. How high at every place of the way is a shape key
each, soft bumps that lie over each other, and `run` says how much of each there is. The way is the one that water takes: straight down as far as the cheek lets it.

A mesh is made for a figure once its tears are spoken of, and stands among its others after them (`stage.Figure._weeps`)."""

from __future__ import annotations

import numpy

from . import files
from .skins import Mesh
from .tape import np

NAME = "tears"
#: Places along a tear's way whose height is a shape key each, and the rows of the strip's points between two of them; columns across it, and across the rim of a lid.
KEYS, ROWS, ACROSS = 36, 2, 11
#: In an eyeball's radii: half the width of the strip; how far under the skin it lies at rest; how far the drop is raised from there, how much of that the wet way behind it is, and how far what stands along the lid.
WIDE, UNDER, DROP, WET, RIM = .22, .05, .16, .405, .14
#: When in the course of one tear the drop of the right eye and of the left one leaves its lid, and when it has fallen; and until when the eyes fill before that.
COURSE, FILLS = {"right": (.20, .84), "left": (.36, 1.0)}, .2

#: How it looks: how much it mirrors, of what a white metal does, and how rough it is. Water mirrors far less, and sharply; but it also bends what is behind it, whose bright and dark sides are what one sees of a tear, and this has none of that.
MIRRORS, ROUGH = .10, .13


class Face:
    """The triangles of a face as it is at rest, looked at from the front."""

    def __init__(self, skins, name):
        m = skins.meshes[name]
        self.points = _own(m, m.points)
        start = numpy.cumsum(m.face_sizes) - m.face_sizes
        self.tris = m.corners[numpy.concatenate([numpy.stack([f := start[m.face_sizes > i + 1], f + i, f + i + 1], 1) for i in range(1, int(m.face_sizes.max()) - 1)])]
        self.tris = self.tris[~m.hidden[self.tris].any(1)]
        T = self.points[self.tris]
        n = numpy.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
        size = numpy.linalg.norm(n, axis=1)
        ahead = (n[:, 1] < 0) & (size > 1e-14)
        self.tris, T = self.tris[ahead], T[ahead]
        smooth = numpy.zeros_like(self.points)
        for k in range(3):
            numpy.add.at(smooth, self.tris[:, k], n[ahead])
        self.normals = smooth / numpy.maximum(numpy.linalg.norm(smooth, axis=1, keepdims=True), 1e-12)
        self.T, self.low, self.high = T, T[:, :, (0, 2)].min(1), T[:, :, (0, 2)].max(1)

    def at(self, x, z):
        """What is seen from the front at a place: `(the triangle's points, their shares, the place, the normal)`, or None."""
        q = numpy.array([x, z])
        k = numpy.flatnonzero(((self.low <= q) & (q <= self.high)).all(1))
        if not len(k):
            return None
        a, b, c = (self.T[k, i][:, (0, 2)] for i in range(3))
        area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        v = ((q[0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (q[1] - a[:, 1]) * (c[:, 0] - a[:, 0])) / area
        w = ((b[:, 0] - a[:, 0]) * (q[1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (q[0] - a[:, 0])) / area
        s = numpy.stack([1 - v - w, v, w], 1)
        there = numpy.flatnonzero((s >= -1e-6).all(1))
        if not len(there):
            return None
        y = (s[there] * self.T[k[there], :, 1]).sum(1)
        i = there[y.argmin()]
        of, s = self.tris[k[i]], s[i]
        n = s @ self.normals[of]
        return of, s, s @ self.points[of], n / max(numpy.linalg.norm(n), 1e-12)


def _own(m, P):
    P = numpy.asarray(P, float)
    return P if m.own is None else P @ m.own[0][:3, :3].T + m.own[0][:3, 3]


def _lid(face, eye, size, x):
    """The edge of the lower lid under the eye at one x: where on the way down over the eye the face lies before the ball again after the last place at which the ball is seen; None beside the eye."""
    seen, edge = False, None
    for z in numpy.arange(eye[2] + .7 * size, eye[2] - 1.2 * size, -size / 60):
        ball = eye[1] - numpy.sqrt(max(size * size - (x - eye[0]) ** 2 - (z - eye[2]) ** 2, 0.0))
        if (got := face.at(x, z)) is None or got[2][1] > ball + .02 * size:
            seen, edge = True, None
        elif seen and edge is None:
            edge = z
    return edge


def _way(face, others, eye, size, inward, z) -> list:
    """The places that a tear goes by from under a lid, `size / 10` apart: down, as far aside as the cheek has it, until under the jaw, or in a beard."""
    x, step = eye[0] + .30 * inward * size, .1 * size
    z = z if z is not None else eye[2] - .6 * size
    out, aside, top, missed, before = [], 0.0, z, 0, None
    while len(out) < 160 and missed < 3:
        got = face.at(x, z)
        if got is not None and top - z > size and any((o := other.at(x, z)) is not None and o[2][1] < got[2][1] - .05 * size for other in others):
            break
        near = [g[3] for d in ((0, 0), (.25, 0), (-.25, 0), (0, -.25), (0, .25), (.15, -.4), (-.15, -.4)) if (g := face.at(x + d[0] * size, z + d[1] * size)) is not None]
        if not near or (n := numpy.mean(near, 0) / max(numpy.linalg.norm(numpy.mean(near, 0)), 1e-9))[2] < -.72:
            break
        if got is not None and before is not None and got[2][1] - before > .5 * size:
            break  # beyond the jaw there is the neck
        missed, before = (0, got[2][1]) if got is not None else (missed + 1, before)
        out.append((x, z))
        down = numpy.array([0, 0, -1.0]) + n[2] * n  # along the skin
        aside = .8 * aside + .2 * numpy.clip(down[0] / max(-down[2], .3), -.7, .7)
        long = numpy.sqrt(1 + aside * aside + (n[2] / min(n[1], -.4)) ** 2)  # how far it is along the skin for one down
        x, z = x + aside * step / long, z - step / long
    return out[:len(out) - missed]


def _bumps(at, count):
    """How much of each of so many soft bumps in a row lies over places from 0 to 1, together 1."""
    d = numpy.abs(numpy.asarray(at, float)[:, None] * (count - 1) - numpy.arange(count))
    return numpy.where(d < 1, 2 / 3 - d * d + d ** 3 / 2, numpy.where(d < 2, (2 - d) ** 3 / 6, 0.0))


def face_of(figure) -> str | None:
    """The mesh that is the skin under its eyes."""
    skins, c, hits = figure.file.skins, figure.card, {}
    S = figure._at_rest
    spots = [p[1:] for n, p in c.places.items() if n in ("forehead", "chin", "left cheek", "right cheek") and len(p) == 4]
    for n in skins.meshes if len(spots) > 2 else ():
        if n not in c.hidden and n not in c.clear and n not in c.inside:
            for x, _, z in spots:
                if (got := _faces(skins, n).at(x, z)) is not None:
                    hits.setdefault((x, z), []).append((got[2][1], n))
    for side in ("left", "right") if not hits else ():
        eye, size = figure.eye(S, side)[0], _size(figure)
        for n in skins.meshes:
            if n not in c.hidden and n not in c.clear and n not in c.inside:
                f = _faces(skins, n)
                for dx, dz in ((-.3, -1.3), (.3, -1.3), (0, -1.7), (0, 1.6)):
                    if (got := f.at(eye[0] + dx * size, eye[2] + dz * size)) is not None:
                        hits.setdefault((side, dx, dz), []).append((got[2][1], n))
    first = sorted(min(v)[1] for v in hits.values())
    return max(first, key=first.count) if first else None


def _faces(skins, name) -> Face:
    kept = skins.__dict__.setdefault("_faces", {})
    if name not in kept:
        kept[name] = Face(skins, name)
    return kept[name]


def _size(figure) -> float:
    """How large its eyeballs are, a radius: as far as their front, where the card says it, else by how far they are from each other."""
    if "glint" in figure.card.eyes:
        return float(figure.card.eyes["glint"][1])
    left, right = (figure.eye(figure._at_rest, s)[0] for s in ("left", "right"))
    return .19 * float(numpy.linalg.norm(left - right))


def lay(figure) -> bool:
    """Makes the skin of its tears, `NAME`, of the figure's file, if it has a face to run down; whether it has."""
    skins = figure.file.skins
    if NAME in skins.more:
        return skins.more[NAME] is not None
    skins.more[NAME] = None
    if not weeps(figure.card) or (name := face_of(figure)) is None:
        return False
    m, face, size, S = skins.meshes[name], _faces(skins, name), _size(figure), figure._at_rest
    others = [_faces(skins, n) for n in skins.meshes if n != name and n not in {*figure.card.hidden, *figure.card.clear, *figure.card.inside}]
    P, N, F, of, shares, keys = [], [], [], [], [], {}

    def laid(places, moves):
        """One sheet of `rows x columns` places `(x, z, how far out it lies)`, across what is wet in each row, and what raises it: a key's name and how far each of them goes for it."""
        rows, columns = len(places), len(places[0])
        first, last = len(P), next(got for row in places for x, z, _ in row if (got := face.at(x, z)) is not None)
        for row in places:
            last = face.at(*row[columns // 2][:2]) or last
            _, _, mid, up = last
            for x, z, out in row:
                here = mid[1] - ((x - mid[0]) * up[0] + (z - mid[2]) * up[2]) / min(up[1], -.3)  # on the plane of the row's middle: beside a nose, under a lid, what is seen from the front there is something else
                got = face.at(x, z)
                tri, s, p, n = got if got is not None and abs(got[2][1] - here) < .3 * size else last
                p = numpy.array([x, here + float(numpy.clip(p[1] - here, -.1 * size, .1 * size)) * (p is not mid), z])
                P.append(p + out * n), N.append(n), of.append(tri), shares.append(s)
        i = first + numpy.arange(rows * columns).reshape(rows, columns)
        a, b, c, d = i[:-1, :-1].ravel(), i[1:, :-1].ravel(), i[1:, 1:].ravel(), i[:-1, 1:].ravel()
        tris = numpy.concatenate([numpy.stack([a, b, c], 1), numpy.stack([a, c, d], 1)])
        q = numpy.array(P)[tris]
        if (numpy.einsum("ij,ij->i", numpy.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), numpy.array(N)[tris[:, 0]]) < 0).mean() > .5:
            tris = tris[:, ::-1]
        F.append(tris)
        for key, much in moves.items():
            keys[key] = first, numpy.asarray(much, float).reshape(-1)

    for side in ("left", "right"):
        eye, inward = figure.eye(S, side)[0], 1 if side == "right" else -1
        xs = eye[0] + size * numpy.linspace(-.78, .78, 27)
        z = numpy.array([numpy.nan if (v := _lid(face, eye, size, x)) is None else v for x in xs])
        there = numpy.isfinite(z)
        if there.any():  # those that hang together about the eye's middle
            k = numpy.flatnonzero(there)
            there = max(numpy.split(k, numpy.flatnonzero(numpy.diff(k) > 1) + 1), key=len)
        if len(there := there if there.dtype != bool else ()) > 8:
            xs, z = xs[there], z[there]
            z = numpy.convolve(numpy.pad(z, 2, "edge"), [.1, .2, .4, .2, .1], "valid")
            u = numpy.linspace(-1, 1, ACROSS)
            ends = 1 - numpy.linspace(-1, 1, len(xs)) ** 4
            hump = (1 - u * u)[None] * ends[:, None]
            laid([[(x, zz + .02 * size - .065 * size * (1 + v), -UNDER * size * (1 + 5 * (1 - e))) for v in u] for x, zz, e in zip(xs, z, ends)], {f"{side} rim": RIM * size * hump})
        middle = numpy.interp(eye[0] + .30 * inward * size, xs, z) if len(there) > 8 else None
        way = numpy.array(_way(face, others, eye, size, inward, middle))
        if len(way) < 12:
            continue
        for _ in range(2):  # it wavers no faster than the drop is long
            way[1:-1] = numpy.stack([numpy.convolve(numpy.pad(way[:, k], 4, "reflect", reflect_type="odd"), numpy.ones(9) / 9, "valid") for k in (0, 1)], 1)[1:-1]
        d = numpy.concatenate([[0], numpy.cumsum(numpy.linalg.norm(numpy.diff(way, axis=0), axis=1))])
        at = numpy.linspace(0, 1, (KEYS - 1) * ROWS + 1)
        way = numpy.stack([numpy.interp(at, d / d[-1], way[:, k]) for k in (0, 1)], 1)
        along = numpy.gradient(way, axis=0)
        aside = numpy.stack([-along[:, 1], along[:, 0]], 1) / numpy.linalg.norm(along, axis=1, keepdims=True)
        u = numpy.linspace(-1, 1, ACROSS)
        bumps = _bumps(at, KEYS)
        hump, ends = (1 - u * u) ** 1.5, numpy.clip((1 - at) * 5, 0, 1) * numpy.clip(at * 12 + .4, 0, 1)
        laid([[(*(w + v * WIDE * size * a), -UNDER * size) for v in u] for w, a in zip(way, aside)], {f"{side} {k}": DROP * size * (ends * bumps[:, k])[:, None] * hump for k in range(KEYS)})
    if not F:
        return False
    P, N, of, shares = numpy.array(P), numpy.array(N), numpy.array(of), numpy.array(shares)
    total = len(P)
    W = numpy.zeros((m.n, len(m.meta["groups"])))
    W[m.weight_point, m.weight_group] = m.weight
    W = numpy.einsum("ni,nij->nj", shares, W[of])
    W = W / numpy.maximum(W.sum(1, keepdims=True), 1e-9)
    rows = []
    for key, _, _, _, at, by in m.keys:
        full = numpy.zeros((m.n, 3))
        full[at] = by if m.own is None else by @ m.own[0][:3, :3].T
        rows.append((key, numpy.einsum("ni,nij->nj", shares, full[of])))
    for key, (first, much) in keys.items():
        moves = numpy.zeros((total, 3))
        moves[first:first + len(much)] = much[:, None] * N[first:first + len(much)]
        rows.append((key, moves))
    faces, groups = numpy.concatenate(F), m.meta["groups"]
    A, meta = files.mesh_data(dict(points=P, normals=N, faces=faces, uv=numpy.zeros((faces.size, 2)), bones=numpy.tile(numpy.arange(len(groups)), (total, 1)), weights=numpy.where(W > 1e-5, W, 0.0), keys=rows), groups.__getitem__, NAME)
    known = {k: (k, v, lo, hi) for k, v, lo, hi, _, _ in m.keys}
    meta["keys"] = [known.get(k[0], k) for k in meta["keys"]]
    meta["stages"] = [s for s in m.meta["stages"] if s["kind"] in ("skin", "lattice")]
    made = Mesh(NAME, A, meta)
    made.like, made.asks = name, {k: f"{figure.card.body['head'][0][0]}|prop:{NAME} {k}" for k in keys}
    skins._bind(made)
    skins.more[NAME] = made
    return True


def weeps(card) -> bool:
    """Whether a figure of this card has eyes in a head."""
    return "head" in card.body and ("bone" in card.eyes or {"left", "right"} <= set(card.eyes))


def run(told: dict, head: str, much: dict, n: int) -> None:
    """Puts what is wet by now into what a rig is told: `much`, how far the tears of each side are."""
    soft = lambda v: (v := np.clip(v, 0.0, 1.0)) * v * (3.0 - 2.0 * v)  # noqa: E731
    for side, v in much.items():
        v = np.maximum(np.asarray(v, float) * np.ones(n), 0.0)
        whole = np.floor(v - 1e-6 * (v > .5))  # at 1 the first is done, not the second begun
        c, again = v - whole, np.clip(whole, 0.0, 1.0)  # how far this one is, and whether one has been before it
        leaves, gone = COURSE[side]
        q = np.clip((c - leaves) / (gone - leaves), 0.0, 1.0)
        fills = soft(c / FILLS)
        told[f"{head}|prop:{NAME} {side} rim"] = np.clip((again * .45 + (1.0 - again * .45) * fills) * (1.0 - .55 * soft(4.0 * q)), 0.0, 1.0)
        s = -.06 + 1.12 * (.35 * q + .65 * q * q)  # it hangs at the lid first, and then runs
        there = soft(6.0 * q) * soft((1.0 - q) * 12.0)
        for k in range(KEYS):
            at = k / (KEYS - 1)
            wet = np.maximum(again, soft((s - at) / .06 + .2) * soft(q * 20.0)) * WET * (1.0 + .17 * float(numpy.sin(9.1 * at + 1.7 * len(side)) * numpy.sin(23.0 * at)))
            behind = (s - at) * (KEYS - 1)  # the drop is blunt below and drawn out above
            drop = there * np.exp(-behind * behind / np.where(behind > 0, 3.6, 1.0))
            told[f"{head}|prop:{NAME} {side} {k}"] = np.clip(wet + (1.0 - wet) * drop, 0.0, 1.0)


__all__ = ["NAME", "lay", "run", "weeps"]
