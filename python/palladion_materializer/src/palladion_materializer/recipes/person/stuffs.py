"""What a place of a person's mesh is: clothes, bare skin, or what else a head has (hair, a hat, glasses). A net tells it in pictures (``detect.stuffs``): best
in the very picture that the mesh was made from, less well in pictures of the mesh from its sides, hardly from behind. So what the pictures say is spread over
the surface, where it stops at a border of colours and in a fold, and what none shows is told by its colour as well."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Callable

import numpy as np

from ..colour import lab, step
from ..rays import Rays
from . import detect
from .surface import Surface, View, edges, normals, smoothed, mean_of

CLOTH, SKIN, HAIR = range(3)


@dataclass
class Shot:
    """A picture of the mesh: its pixels as the net saw them, and what takes places to them."""

    view: View  # what is seen of the mesh from there
    to: np.ndarray | None  # (3, 2): what takes the view's pixels to the picture's; None: it is a picture of the view itself
    picture: np.ndarray
    much: float  # how much its word counts
    back: Callable[[np.ndarray], np.ndarray] = lambda x: x  # noqa: E731 - from where the mesh lies now to where the view was taken


def _said(shot: Shot, x: np.ndarray, n: np.ndarray, face: np.ndarray) -> np.ndarray:
    """What a picture says that places are, (places, 3), as much as it shows of each. ``face``: the marks of the face in the picture."""
    v, out = shot.view, np.zeros((len(x), 3))
    px = v.pixels(shot.back(x))
    i, j = (np.clip(px[:, k].astype(int), 0, v.size - 1) for k in (0, 1))
    shows = (px[:, 2] < v.far[j * v.size + i] + 3 / v.k) & (px[:, :2] > 0).all(1) & (px[:, :2] < v.size).all(1)
    shows = shows * np.clip(-(n @ v.axes[1]), 0, 1)
    at = px[:, :2] if shot.to is None else np.c_[px[:, :2], np.ones(len(px))] @ shot.to
    low, high = face.min(0), face.max(0)
    tall, (h, w) = float((high - low).max()), shot.picture.shape[:2]
    for wide in (2.2, 3.4):
        middle = (low + high) / 2 + (0, .10 * wide * tall)
        said, back = detect.stuffs(shot.picture, middle, wide * tall)
        q = ((at - back[:, 2]) @ np.linalg.inv(back[:, :2]).T).astype(int)
        ok = (q >= 2).all(1) & (q < len(said) - 2).all(1) & (at > 0).all(1) & (at < (w, h)).all(1)
        q = np.clip(q, 0, len(said) - 1)
        s = said[q[:, 1], q[:, 0]]  # nothing, hair, body, face, clothes, worn
        out += np.stack([s[:, 4], s[:, 2] + s[:, 3], s[:, 1] + .5 * s[:, 5]], 1) * (ok * shows)[:, None]
    return shot.much * out


def _colours(said: np.ndarray, c: np.ndarray) -> list[np.ndarray]:
    """Some colours of what the picture that a mesh was made from shows as clothes, as skin and as hair."""
    share, rng = said / np.maximum(said.sum(1, keepdims=True), 1e-9), np.random.default_rng(0)
    return [c[rng.permutation(np.flatnonzero((said.sum(1) > .3) & (share[:, k] > .85)))[:500]] for k in range(3)]


def _checked(said: np.ndarray, c: np.ndarray, own: list[np.ndarray]) -> np.ndarray:
    """What a picture from another side says, where the colour isn't against it: from behind, long hair is a coat to the net."""
    from scipy.spatial.distance import cdist

    some = np.flatnonzero(said.sum(1) > 1e-6)
    like = np.zeros((len(some), 3))
    for k, its in enumerate(own):
        if len(its) > 100:
            like[:, k] = np.exp(-(cdist(c[some], its) / 7) ** 2).mean(1)
    first, best = said[some].argmax(1), like.argmax(1)
    rows = np.arange(len(some))
    wrong = (like[rows, best] > .02) & (like[rows, first] < .15 * like[rows, best])
    out = said.copy()
    out[some[wrong]] = .3 * said[some[wrong]].sum(1, keepdims=True) * np.eye(3)[best[wrong]]
    return out


def _bearded(out: np.ndarray, x: np.ndarray, c: np.ndarray, mean, face: np.ndarray, wide: float) -> np.ndarray:
    """To the net a beard is skin of the face; but it hangs from it. ``c``: the colours. It is there if the chin isn't of the colour of the cheeks."""
    from scipy.spatial import cKDTree

    if len(x) < 100 or not len(mean.indices):  # too little of it to say
        return out
    tree = cKDTree(x)
    tone = np.median(c[tree.query(face[[50, 280, 101, 330, 5, 195, 151, 9]], 12)[1].ravel()], 0)
    dull = np.linalg.norm(c[:, 1:], axis=1) / np.maximum(c[:, 0], 5) < .6 * np.linalg.norm(tone[1:]) / tone[0]
    other = np.linalg.norm((c - tone) / (24, 11, 11), axis=1) > 1.3
    long = np.median(np.linalg.norm(x[mean.indices[:4000]] - x[np.repeat(np.arange(len(x)), np.diff(mean.indptr))[:4000]], axis=1))
    if not long > 0:
        return out
    much = smoothed((other & (dull | (c[:, 0] < .5 * tone[0]))) * 1.0, mean, int(np.clip(2 * (.03 * wide / long) ** 2, 2, 60)))
    if np.median(much[tree.query(face[[152, 148, 377, 176, 400, 149, 378, 175]], 12)[1]]) < .5:
        return out
    low = (x[:, 2] < face[2, 2]) * (1 - step(np.linalg.norm(x - face[152], axis=1) / wide, .75, .95))  # under the nose, as far as the ears
    k = (step(much, .35, .6) * low)[:, None] * out[:, 1:2]
    return out + k * (-1.0 * np.eye(3)[SKIN] + np.eye(3)[HAIR])


def told(s: Surface, near: np.ndarray, face: np.ndarray, shots: list[Shot], wide: float, log=lambda *_: None, beard: bool = True) -> np.ndarray:
    """How surely each point is clothes, skin or hair (points, 3), 1 together. ``near``: the points that are asked about; ``face``: the marks of the face in
    space; ``wide``: how wide that is; ``beard``: whether there may be one."""
    from scipy.sparse import coo_matrix, diags
    from scipy.sparse.linalg import splu
    from scipy.spatial import cKDTree

    on = np.flatnonzero(near)
    f = s.faces[near[s.faces].all(1)]
    number = np.full(len(s.points), -1)
    number[on] = np.arange(len(on))
    e = edges(number[f])
    x, n, mean = s.points[on], normals(s.points, s.faces)[on], mean_of(number[f], len(on))
    c = smoothed(lab(s.colours)[on], mean, 2)
    says, own = np.zeros((len(on), 3)), None
    for shot in shots:
        px = shot.view.pixels(shot.back(face))[:, :2]
        said = _said(shot, x, n, px if shot.to is None else np.c_[px, np.ones(len(px))] @ shot.to)
        says += said if own is None else _checked(said, c, own)
        if own is None:
            own = _colours(said, c)
    # Over a border of colours, and out of a fold, little goes.
    a, b = e.T
    way = x[b] - x[a]
    bent = np.clip(((n[b] - n[a]) * -way).sum(1) / np.maximum(np.linalg.norm(way, axis=1), 1e-9), 0, 1)  # a hollow: the two look at one another
    far = np.linalg.norm((c[a] - c[b]) * (.7, 1, 1), axis=1)
    much = np.exp(-(far / 5) ** 2) * np.exp(-(bent / .35) ** 2) + 1e-3
    lap = coo_matrix((np.r_[much, much], (np.r_[a, b], np.r_[b, a])), (len(on),) * 2).tocsr()
    lap = diags(np.asarray(lap.sum(1)).ravel()) - lap

    def spread(says: np.ndarray) -> np.ndarray:
        solve = splu((lap + diags(.02 * says.sum(1) + 1e-6)).tocsc())
        out = np.stack([solve.solve(.02 * says[:, k]) for k in range(3)], 1)
        return np.clip(out, 0, 1) / np.maximum(np.clip(out, 0, 1).sum(1, keepdims=True), 1e-9)

    first = spread(says)
    sure = np.flatnonzero(says.sum(1) > .5)
    if len(sure) > 400:  # what no picture shows is as what is of its colour and not far from it
        some = np.random.default_rng(0).permutation(sure)[:12000]
        like = lambda i: np.c_[c[i] * (.6, 1, 1) / 7, x[i] / (.45 * wide)]  # noqa: E731
        d, k = cKDTree(like(some)).query(like(np.arange(len(on))), 24)
        w = np.exp(-d ** 2)
        says = says + .35 * (first[some][k] * w[..., None]).sum(1) / np.maximum(w.sum(1), .3)[:, None]
        first = spread(says)
    first = _bearded(first, x, lab(s.colours)[on], mean, face, wide) if beard else first
    out = np.zeros((len(s.points), 3))
    out[on] = first
    log(f"of its {len(on)} points about the neck {np.bincount(first.argmax(1), minlength=3).tolist()} are clothes, skin and hair")
    return out


def around(s: Surface, face: np.ndarray, wide: float) -> list[Shot]:
    """Pictures of a mesh from its sides."""
    middle, out, rays = face.mean(0) - (0, -.2 * wide, .35 * wide), [], Rays(s.points, s.faces)
    for turn, much in ((0, .25), (40, .3), (-40, .3), (80, .2), (-80, .2), (125, .05), (-125, .05), (180, .05)):
        v = View([s], middle, 3.2 * wide, 640, turn, rays=rays)
        out.append(Shot(v, None, v.picture(.35, 200), much))
    return out
