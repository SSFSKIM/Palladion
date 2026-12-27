"""A figure that a script builds: bones, solids that go with them, and skins that they bend (`Figure.made`). It fills the record that a model's file fills
(`files.Record`), so that poses, acts, walks and rehearsal know no difference."""

from __future__ import annotations

import hashlib
import json
from collections.abc import Callable, Mapping, Sequence

import numpy as np

from palladion.core.nodes import Light, Surface
from palladion.mobject.frame import linear_of
from palladion.rig.reads import now
from palladion.three_d.shapes import lattice

from . import files
from . import turns as T
from .bones import Rig
from .skins import Skins

#: What a card may say of a figure, all of which a script may.
TABLES = ("body", "eyes", "limbs", "places", "own", "hangs", "breath", "stands", "face", "expressions", "shapes", "fingers", "always", "goes", "sides", "key_sides", "face_middle", "hidden")


class Skin:
    """What bends with a figure's bones: `P.Skin(tube, along=("tail 1", "tail 2", "tail 3"), to=(0, .9, .1))`. `solid` is any solid of the script, a `Tube`, a
    `ParametricSurface`, a `Mesh`, or a group of them, where it is at rest; it keeps its colours, pictures and material, and they may be animated.

    `along`: the bones that its points lie along, from where it hangs to its end; each point goes with the nearest, and near a joint with both, over `blend` of the
    shorter one's length: 1 is soft all along, a tail, and .3 an elbow. `to` is where the last bone ends, if no bone begins there. Several chains, `along=[("spine", "neck"),
    ("spine", "left leg", "left foot")]`, for one skin over a whole body: a point goes with the chains that it is near. Or weights of your own: `weights`, points by bones, with
    `along` the bones; the points are then those of a `Mesh`, as you gave them.

    `shapes`: shape keys, by name; each a function from the points, n x 3, to where they are when it is 1. A line of a card names them, `own={"puffs": ["key:puff 1"]}`.
    What turns on its way goes round by its middle: `shapes={"shut": (there, halfway)}`, whose second gives how far off the straight way each point is at half, as where it would lie.
    `volume=False` bends it as most engines do, which flattens a joint that turns far."""

    def __init__(self, solid, along: Sequence, *, to=None, blend: float = 1.0, weights=None, shapes: Mapping[str, Callable] | None = None, volume: bool = True):
        chains = [tuple(along)] if all(isinstance(b, str) for b in along) else [tuple(c) if isinstance(c, (list, tuple)) else () for c in along]
        if not chains or not all(chains) or not all(isinstance(b, str) for c in chains for b in c):
            raise TypeError(f'P.Skin(along={along!r}): the names of bones, ("tail 1", "tail 2"), or a list of such chains')
        if weights is not None and len(chains) != 1:
            raise TypeError("P.Skin(weights=...): with weights of your own `along` is one row of bones, one for each column")
        if not 0 < blend <= 1:
            raise ValueError(f"P.Skin(blend={blend!r}): above 0 and up to 1, of the shorter bone's length at a joint")
        for name, of in (shapes or {}).items():
            if not callable(of) and not (isinstance(of, tuple) and len(of) == 2 and all(map(callable, of))):
                raise TypeError(f"P.Skin(shapes={{{name!r}: ...}}): a function that takes the points, n x 3, and gives where they are when it is 1; or that and one for its middle")
        self.solid, self.chains, self.to, self.blend, self.volume = solid, chains, to, float(blend), bool(volume)
        self.weights, self.shapes = None if weights is None else np.asarray(weights, float), dict(shapes or {})


# -- what a script's solids are as meshes ------------------------------------------------------------
def _nodes(node):
    yield node
    for c in node.children:
        yield from _nodes(c)


def _world(node, top=None) -> np.ndarray:
    """From a node's own space to that of the outermost that it is in, or that `top` is in, as this line of the script has them."""
    M = np.eye(4)
    while node is not None:
        A = np.eye(4)
        A[:3, :3], A[:3, 3] = now(linear_of(node), what := "where a part of a figure is"), now(list(node.current("translation")), what)
        if any(k := now(list(node.current("skew")), what)):
            size = now(list(node.current("scale")), what)
            A[:3, :3] = A[:3, :3] / size @ np.array([[1, k[0], k[1]], [0, 1, k[2]], [0, 0, 1]]) * size
        M, node = A @ M, None if node is top else node.parent
    return M


def _mesh(node):
    """The points, normals (None: each triangle its own), triangles and picture coordinates of a surface, before its node's transform."""
    if node.mesh is not None:
        P, tris, N = (np.asarray(a) for a in node.mesh)
        P, tris = P.reshape(-1, 3), tris.reshape(-1, 3).astype(int)
        return P, N.reshape(-1, 3) if len(N) else None, tris, np.zeros((len(P), 2)) if node.uvs is None else np.asarray(node.uvs, float).reshape(-1, 2)
    from palladion.three_d.coloring import grid_points

    nu, nv = node.samples
    if any(c.has_time for c in node.components[:3]):
        raise ValueError("a part of a figure that changes its shape as the film plays: hang it from the figure instead, `figure[\"bone\"].add(it)`")
    P, tris = grid_points(node), lattice(nu, nv)
    if len(P) != nu * nv:
        raise ValueError("a surface that isn't there everywhere can't be a part of a figure")
    n = np.cross(P[tris[:, 1]] - P[tris[:, 0]], P[tris[:, 2]] - P[tris[:, 0]])
    N = np.stack([np.bincount(tris.ravel(), np.repeat(n[:, c], 3), len(P)) for c in range(3)], 1)
    what = np.round(P * 2e6).astype(np.int64)  # a seam and a pole are one place
    _, one = np.unique(what, axis=0, return_inverse=True)
    N = np.stack([np.bincount(one.ravel(), N[:, c]) for c in range(3)], 1)[one.ravel()]
    u, v = np.meshgrid(np.linspace(0, 1, nu), np.linspace(0, 1, nv), indexing="ij")
    return P, T.unit(N), tris, np.stack([u.ravel(), v.ravel()], 1)


def _placed(node, top=None):
    """The same where it is in the space of what it is in."""
    P, N, tris, uv = _mesh(node)
    M = _world(node, top)
    if np.linalg.det(M[:3, :3]) < 0:
        tris = tris[:, ::-1]
    return P @ M[:3, :3].T + M[:3, 3], None if N is None else T.unit(N @ np.linalg.inv(M[:3, :3])), tris, uv


def _threads(thing, placed=True) -> list:
    """Of what is drawn of lines, words and curves in a thing itself, not in its members, thin rods along them: rehearsal shows where they are. Not
    `placed`: in the space of what it is in."""
    from palladion.mobject.typeset import MeasureProviderUnset, TypesetMeasureError
    from palladion.three_d.coloring import SpaceHandle

    if isinstance(thing, SpaceHandle) or not thing._has_own_points():
        return []
    M = np.eye(4) if thing.node.parent is None or not placed else _world(thing.node.parent)
    try:
        groups = thing._point_groups(True)
    except (MeasureProviderUnset, TypesetMeasureError):  # words whose size nobody knows yet: they are in the film
        return []
    out = []
    for points, *_ in groups:
        P = np.asarray(points, object)
        if len(P) < 2 or any(not isinstance(v, (int, float, np.number)) for v in P.ravel()):
            continue
        P = P.astype(float) @ M[:3, :3].T + M[:3, 3]
        P = P[np.r_[True, np.linalg.norm(np.diff(P, axis=0), axis=1) > 1e-6]]
        if len(P) < 2:
            continue
        d = T.unit(np.gradient(P, axis=0) + 1e-12)
        x = T.unit(np.cross(d, np.where(np.abs(d[:, 2:]) < .9, [[0, 0, 1.0]], [[1.0, 0, 0]])))
        y, thick = np.cross(d, x), .004 * max(float(np.ptp(P, 0).max()), .05)
        ring = np.stack([P + thick * (np.cos(a) * x + np.sin(a) * y) for a in np.arange(4) * 2 * np.pi / 3], 1).reshape(-1, 3)
        out.append((ring, None, lattice(len(P), 4), np.zeros((len(ring), 2))))
    return out


def _faced(P, N, tris, uv, cornered=False):
    """With normals, which one that is shaded flat gets by its triangles; for that each has points of its own (`cornered`: has them already)."""
    if N is not None:
        return P, T.unit(N), tris, uv
    if not cornered:
        P, uv = P[tris.ravel()], uv[tris.ravel()]
    return P, np.repeat(T.unit(np.cross(P[1::3] - P[::3], P[2::3] - P[::3])), 3, 0), np.arange(len(P)).reshape(-1, 3), uv


def _finer(rows, tris, long: float, most: int = 200_000):
    """Every edge halved until none is longer: a cylinder has points at its ends alone, and bends where it has some. `rows`: what each point has, its place first. Two
    triangles that share an edge halve it alike, on either side of a seam too."""
    while True:
        E = tris[:, [[0, 1], [1, 2], [2, 0]]]
        cut = np.linalg.norm(rows[E[..., 0], :3] - rows[E[..., 1], :3], axis=2) > long
        if not cut.any():
            return rows, tris
        if len(tris) > most:
            raise ValueError(f"a skin with more than {most} triangles: its bones are short for its size; give it fewer, or a solid with points of its own")
        ends, of = np.unique(np.sort(E[cut], 1), axis=0, return_inverse=True)
        middle = np.full(cut.shape, -1)
        middle[cut] = len(rows) + of.ravel()
        rows = np.concatenate([rows, (rows[ends[:, 0]] + rows[ends[:, 1]]) / 2])
        out = [tris[~cut.any(1)]]
        for k in range(3):  # turned so that the first edge is cut, and the second where two are
            j = [(k + i) % 3 for i in range(3)]
            a, b, c = tris[:, j].T
            ab, bc, ca = middle[:, j].T
            one, two = (ab >= 0) & (bc < 0) & (ca < 0), (ab >= 0) & (bc >= 0) & (ca < 0)
            out += [np.stack(t, 1)[on] for on, ts in ((one, ((a, ab, c), (ab, b, c))), (two, ((a, ab, c), (ab, bc, c), (ab, b, bc)))) for t in ts]
        a, b, c = tris.T
        ab, bc, ca = middle.T
        out += [np.stack(t, 1)[cut.all(1)] for t in ((a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca))]
        tris = np.concatenate(out)


# -- which bone each point goes with ------------------------------------------------------------------
def _soft(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def _along(P, joints, blend):
    """The share that each bone of a chain has in each point, and how far the point lies from it. `joints`: where each begins, and the end of the last."""
    a, d = joints[:-1], np.diff(joints, axis=0)
    long = np.maximum(np.linalg.norm(d, axis=1), 1e-9)
    f = np.clip(((P[:, None] - a) * d).sum(2) / long ** 2, 0, 1)
    off = np.linalg.norm(P[:, None] - (a + f[..., None] * d), axis=2)
    near = off.argmin(1)
    i = np.arange(len(P))
    starts = np.r_[0, np.cumsum(long)]
    # Before a joint and beyond it a point's place along the chain goes on as the bone does, so that the inside of a bend is as soft as its outside.
    at = starts[near] + f[i, near] * long[near]
    up = [np.ones(len(P))]
    for k in range(1, len(long)):
        wide = blend * min(long[k - 1], long[k])
        up.append(_soft((at - starts[k]) / wide + .5))
    up.append(np.zeros(len(P)))
    return np.stack([up[k] - up[k + 1] for k in range(len(long))], 1).clip(0), off[i, near]


class Made(files.Record):
    """The record of a figure that a script builds."""

    def __init__(self, name: str, bones: Mapping, parts: Mapping | None = None, skins: Sequence[Skin] = (), **says):
        if odd := sorted(set(says) - set(TABLES)):
            raise TypeError(f"P.Figure.made({odd[0]}=...): beside bones, parts and skins it takes a card's tables: {', '.join(TABLES)}")
        self.name = str(name)
        self.at = _stand(self.name, bones)
        self.parts = {b: list(of) if isinstance(of, (list, tuple)) else [of] for b, of in (parts or {}).items()}
        skins = [skins] if isinstance(skins, Skin) else list(skins)
        for b in [*self.parts, *(b for s in skins for c in s.chains for b in c)]:
            if b not in self.at:
                raise KeyError(f"P.Figure.made({self.name!r}): there is no bone {b!r}: it has {', '.join(self.at)}")
        names = list(self.at)
        self.looks, self.pictures, self.worn, apart, meshes = {}, {}, {}, [], {}
        for b, things in self.parts.items():
            rows = [(node.key or node.type_name, *_placed(node), self._look(node)) for t in things for node in _nodes(t.node) if isinstance(node, Surface)]
            rows += [("line", *of, dict(color=[.8, .8, .8])) for t in things for h in t.get_family() for of in _threads(h)]
            for called, P, N, tris, uv, look in rows:
                n = _new(f"{b}: {called}", meshes)
                meshes[n] = _one(*_faced(P, N, tris, uv), np.full((tris.size if N is None else len(P), 1), names.index(b)), np.ones((tris.size if N is None else len(P), 1)), []), False
                self.looks[n] = _said(look)
                apart.append(n)
        for skin in skins:
            for node in [node for node in _nodes(skin.solid.node) if isinstance(node, Surface)] or _none(skin):
                n = _new(node.key or f"{skin.chains[0][0]}: {node.type_name}", meshes)
                meshes[n] = self._bent(skin, node, names), skin.volume
                self.looks[n], self.worn[n] = _said(self._look(node)), node
        self.apart = tuple(apart)
        long = {b: max([.02, *(float(np.linalg.norm(M[:3, 3] - self.at[b][1][:3, 3])) for up, M in self.at.values() if up == b)]) for b in names}
        A, meta = {}, {}
        for n, (m, volume) in meshes.items():
            a, meta[n] = files.mesh_data(m, names.__getitem__, "", volume)
            A |= {f"{n}/{k}": v for k, v in a.items()}
        data = files.rig_data(self.name, [files.bone(b, up, M, long[b]) for b, (up, M) in self.at.items()], {n: [k for k, *_ in of["keys"]] for n, of in meta.items()}, {n: m.get("halfway", {}) for n, (m, _) in meshes.items()})
        self.says = _plain(says)
        told = json.dumps([data, meta, self.says, self.looks], sort_keys=True).encode()
        self.key = ("made", hashlib.sha256(b"".join([told, *(k.encode() + np.ascontiguousarray(A[k]).tobytes() for k in sorted(A)), *(np.ascontiguousarray(p).tobytes() for p in self.pictures.values())])).hexdigest())
        self.rig = Rig(data)
        self.skins = Skins(A | {"meta": json.dumps(meta)}, self.rig)

    def _bent(self, skin, node, names) -> dict:
        P, N, tris, uv = _placed(node)
        own, flat = skin.weights, N is None
        if own is not None and own.shape != (len(P), len(skin.chains[0])):
            raise ValueError(f"P.Skin(weights=...): {own.shape[0]} by {own.shape[1] if own.ndim > 1 else 1}, and the mesh has {len(P)} points for {len(skin.chains[0])} bones")
        joints = []
        for chain in skin.chains:
            at = [self.at[b][1][:3, 3] for b in chain]
            if skin.to is not None and len(skin.chains) == 1:
                end = np.asarray(skin.to, float)
            else:  # where a bone begins that goes on from it, else as far again
                on = [M[:3, 3] for up, M in self.at.values() if up == chain[-1]]
                end = on[0] if on else at[-1] + (at[-1] - at[-2] if len(at) > 1 else P[np.linalg.norm(P - at[-1], axis=1).argmax()] - at[-1])
            joints.append(np.array([*at, end]))
        shorts = [min(np.linalg.norm(np.diff(j, axis=0), axis=1)) for j in joints if len(j) > 2]
        rows = np.concatenate([P, uv, np.zeros((len(P), 3)) if flat else N, *([own] if own is not None else [])], 1)
        if shorts and own is None:
            rows, tris = _finer(rows, tris, max(skin.blend, .35) * float(min(shorts)) / 2.5)
        if flat:
            rows = rows[tris.ravel()]
        P, N, tris, uv = _faced(rows[:, :3], None if flat else rows[:, 5:8], tris, rows[:, 3:5], cornered=True)
        if own is not None:
            W, B = rows[:, 8:], np.array([names.index(b) for b in skin.chains[0]])
        else:
            of, W = sorted({names.index(b) for c in skin.chains for b in c}), None
            W, B, shares = np.zeros((len(P), len(of))), np.array(of), []
            for chain, j in zip(skin.chains, joints):
                w, off = _along(P, j, skin.blend)
                shares.append((chain, w, off))
            near = np.stack([np.maximum(off, 1e-6) for *_, off in shares], 1)
            near = (near.min(1, keepdims=True) / near) ** 6
            for (chain, w, _), much in zip(shares, (near / near.sum(1, keepdims=True)).T):
                for k, b in enumerate(chain):
                    W[:, of.index(names.index(b))] += w[:, k] * much
        W = np.where(W < 1e-4, 0.0, W)
        W /= np.maximum(W.sum(1, keepdims=True), 1e-12)
        keys, middles = [], {}
        for k, f in skin.shapes.items():
            if isinstance(f, tuple):
                f, middles[f"{k}, halfway"] = f[0], (k, f[1])
            to = np.asarray(f(P.copy()), float)
            if to.shape != P.shape:
                raise ValueError(f"P.Skin(shapes={{{k!r}: ...}}): it is given {P.shape} and gives {to.shape}: where each of the points goes")
            keys.append((k, to - P))
        keys += [(name, np.asarray(f(P.copy()), float) - P) for name, (_, f) in middles.items()]
        return _one(P, N, tris, uv, np.repeat(B[None], len(P), 0), W, keys) | dict(halfway={name: k for name, (k, _) in middles.items()})

    def _look(self, node) -> dict:
        """How rehearsal draws it: its colour, or the picture on it."""
        value = lambda p, n: [float(v) for v in now(np.ravel(np.asarray(node.current(p), object))[:n], "a colour of a part")]  # noqa: E731
        out = dict(color=value("base_color", 3), rough=value("roughness", 1)[0], metal=value("metalness", 1)[0])
        if (on := next((m for m in node.maps if m.kind == "color"), None)) is not None:
            name = f"picture {len(self.pictures)}"
            self.pictures[name] = np.asarray(on.paint.node.pixels)[::-1]
            out["picture"] = name
        return out


def _none(skin):
    raise TypeError(f"P.Skin({skin.solid!r}): a solid, or a group of them; what has no faces can't be bent")


def _said(look) -> dict:
    picture = look.pop("picture", None)
    return dict(materials={"": look}, low=[0, 0], tiles=[1, 1], tint=[1, 1, 1, 1], alpha=None) | ({} if picture is None else dict(picture=picture))


def _one(P, N, tris, uv, bones, weights, keys) -> dict:
    own = tris.size == len(P) and (N[::3] == N[1::3]).all()  # shaded flat, but for what lies in one plane
    firsts, new = files.welded(P, N, [d for _, d in keys], .9999 if own else .5, weights)
    faces = new[tris]
    keep = (faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 2] != faces[:, 0])
    return dict(points=P[firsts], normals=N[firsts], faces=faces[keep], uv=uv[tris[keep]].reshape(-1, 2), bones=bones[firsts], weights=weights[firsts], keys=[(k, d[firsts]) for k, d in keys])


def _new(name, there):
    k, base = 1, name
    while name in there:
        k += 1
        name = f"{base} {k}"
    return name


def _stand(name, bones: Mapping) -> dict:
    """Each bone's parent and how it stands at rest, one that hangs from another after that."""
    if not bones:
        raise ValueError(f"P.Figure.made({name!r}): it has no bones")
    told = {}
    for b, of in bones.items():
        up, at, axes = (None, of, None) if len(of) == 3 and not isinstance(of[0], str) and np.ndim(of[1]) == 0 else (*of, None)[:3]
        if up is not None and up not in bones:
            raise KeyError(f"P.Figure.made({name!r}): the bone {b!r} hangs from {up!r}, which is none")
        M = np.eye(4)
        M[:3, 3] = [float(v) for v in at]
        if axes is not None:
            M[:3, :3] = np.asarray(axes, float)
            if np.abs(M[:3, :3].T @ M[:3, :3] - np.eye(3)).max() > 1e-6:
                raise ValueError(f"P.Figure.made({name!r}): the axes of the bone {b!r} are three columns, each of length 1 and square to the others")
        told[b] = up, M
    out = {}
    while len(out) < len(told):
        more = [b for b, (up, _) in told.items() if b not in out and (up is None or up in out)]
        if not more:
            raise ValueError(f"P.Figure.made({name!r}): {', '.join(b for b in told if b not in out)} hang from each other")
        out |= {b: told[b] for b in more}
    return out


def _plain(x):
    """As a card's file has it: numbers, words, lists and tables."""
    if isinstance(x, Mapping):
        return {str(k): _plain(v) for k, v in x.items()}
    if isinstance(x, (list, tuple, np.ndarray)):
        return [_plain(v) for v in x]
    if isinstance(x, (np.integer, np.floating, np.bool_)):
        return x.item()
    return x


__all__ = ["Made", "Skin", "TABLES"]
