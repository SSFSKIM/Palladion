"""Pictures of meshes straight from a side, what each pixel shows, and the landmarks that a detector finds there: MediaPipe's face (478 points),
body (33) and hands (21), all Apache 2.0, on a processor in under a second."""
from __future__ import annotations

import functools
import os
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix
from scipy.spatial import cKDTree

from palladion.figures.draft import _pieces

MODELS = Path(os.environ.get("PEOPLE_LANDMARKS", "~/pbw/mp")).expanduser()


def normals(P, T):
    n, m = np.zeros_like(P), np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    for i in range(3):
        for c in range(3):
            n[:, c] += np.bincount(T[:, i], m[:, c], len(P))
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def triangles(m):
    """A `people.Mesh` as triangles: which points, and the picture's coordinates of each corner."""
    T, uv = [m.F[:, :3]], [m.uv[:, :3]]
    four = m.F[:, 2] != m.F[:, 3]
    T.append(m.F[four][:, [0, 2, 3]]), uv.append(m.uv[four][:, [0, 2, 3]])
    return np.concatenate(T), np.concatenate(uv)


def joined(m):
    """Which points of a mesh are neighbours, as a matrix."""
    T = triangles(m)[0]
    E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    E = np.unique(np.sort(E[E[:, 0] != E[:, 1]], 1), axis=0)
    return coo_matrix((np.ones(2 * len(E)), (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), (len(m.P),) * 2).tocsr()


def looked_up(im, uv):
    h, w = im.shape[:2]
    x, y = uv[..., 0] % 1 * w - .5, uv[..., 1] % 1 * h - .5
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)
    a, b = (x - i)[..., None], (y - j)[..., None]
    at = lambda j, i: im[np.clip(j, 0, h - 1), np.clip(i, 0, w - 1), :3].astype(float)  # noqa: E731
    return (at(j, i) * (1 - a) + at(j, i + 1) * a) * (1 - b) + (at(j + 1, i) * (1 - a) + at(j + 1, i + 1) * a) * b


class View:
    """What is seen of meshes from in front (`turn` degrees round to its left), `wide` metres across, about `middle`. `back`: what lies furthest."""

    def __init__(self, meshes, middle, wide, size=1024, turn=0.0, back=False, light=.45):
        a = np.radians(-turn)
        self.R = np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]])
        self.middle, self.k, self.size = np.asarray(middle, float), size / wide, size
        self.P, self.T, UV, self.of = [], [], [], []
        n = 0
        for i, m in enumerate(meshes):
            T, uv = triangles(m)
            self.P.append(m.P), self.T.append(T + n), UV.append(uv), self.of.append(np.full(len(T), i))
            n += len(m.P)
        self.P, self.T, uv, self.of = map(np.concatenate, (self.P, self.T, UV, self.of))
        S = self.pixels(self.P)
        t, at, share = _pieces(S, self.T, size, size)
        z = (S[self.T[t], 2] * share).sum(1)
        o = np.lexsort((-z if back else z, at))
        first = o[np.r_[True, at[o][1:] != at[o][:-1]]] if len(o) else o
        self.tri, self.share, self.depth = np.full(size * size, -1), np.zeros((size * size, 3)), np.full(size * size, np.inf)
        self.tri[at[first]], self.share[at[first]], self.depth[at[first]] = t[first], share[first], z[first]
        self._uv, self._meshes, self._light = uv, meshes, light

    def pixels(self, P):
        q = (P - self.middle) @ self.R.T
        return np.stack([self.size / 2 + q[:, 0] * self.k, self.size / 2 - q[:, 2] * self.k, q[:, 1] + 1000.0], 1)

    @functools.cached_property
    def picture(self):
        n = normals(self.P, self.T) @ self.R.T
        on = np.nonzero(self.tri >= 0)[0]
        t, s = self.tri[on], self.share[on]
        c = np.zeros((len(on), 3))
        uv = (self._uv[t] * s[..., None]).sum(1)
        for i, m in enumerate(self._meshes):
            k = self.of[t] == i
            im = m.pictures.get(m.look.get("picture"))
            c[k] = looked_up(im, uv[k]) if im is not None else np.array(m.look.get("color", (.6, .6, .6))) ** (1 / 2.2) * 255
        q = (n[self.T[t]] * s[..., None]).sum(1)
        q /= np.maximum(np.linalg.norm(q, axis=1, keepdims=True), 1e-9)
        l = np.clip(q @ (np.array([-.4, -.8, .45]) / np.linalg.norm([-.4, -.8, .45])), 0, 1)
        out = np.full((self.size * self.size, 3), 150.0)
        out[on] = c * ((1 - self._light) + self._light * 1.35 * l)[:, None]
        return np.clip(out, 0, 255).astype(np.uint8).reshape(self.size, self.size, 3)

    def lift(self, xy):
        """The places on the meshes that pixels show: their triangle, its corners' shares, and how many pixels away the next one shown lay."""
        from scipy.ndimage import distance_transform_edt

        d, (j, i) = distance_transform_edt((self.tri < 0).reshape(self.size, self.size), return_indices=True)
        x, y = (np.clip(np.round(xy[:, k] - .5).astype(int), 0, self.size - 1) for k in (0, 1))
        at = j[y, x] * self.size + i[y, x]
        return self.tri[at], self.share[at], d[y, x]

    def places(self, t, s):
        return (self.P[self.T[t]] * s[..., None]).sum(1)


@functools.lru_cache(None)
def _tool(kind, **_):
    from mediapipe.tasks.python import BaseOptions, vision

    if kind == "face":
        return vision.FaceLandmarker.create_from_options(vision.FaceLandmarkerOptions(base_options=BaseOptions(model_asset_path=str(MODELS / "face_landmarker.task")), num_faces=1, min_face_detection_confidence=.15, min_face_presence_confidence=.15))
    if kind == "pose":
        return vision.PoseLandmarker.create_from_options(vision.PoseLandmarkerOptions(base_options=BaseOptions(model_asset_path=str(MODELS / "pose_landmarker_heavy.task")), min_pose_detection_confidence=.15, min_pose_presence_confidence=.15))
    return vision.HandLandmarker.create_from_options(vision.HandLandmarkerOptions(base_options=BaseOptions(model_asset_path=str(MODELS / "hand_landmarker.task")), num_hands=1, min_hand_detection_confidence=.1, min_hand_presence_confidence=.1))


def found(picture, kind):
    """Pixels of the landmarks in a picture, or None."""
    import mediapipe as mp

    r = _tool(kind).detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(picture)))
    got = {"face": lambda: r.face_landmarks, "pose": lambda: r.pose_landmarks, "hand": lambda: r.hand_landmarks}[kind]()
    if not got:
        return None
    h, w = picture.shape[:2]
    return np.array([[p.x * w, p.y * h, p.z * w] for p in got[0]])


@functools.lru_cache(None)
def _parted():
    from mediapipe.tasks.python import BaseOptions, vision

    return vision.ImageSegmenter.create_from_options(vision.ImageSegmenterOptions(base_options=BaseOptions(model_asset_path=str(MODELS / "parts.tflite")), output_confidence_masks=True, output_category_mask=False))


#: What a place of a person is, in the order in which `parts` says how sure it is of each.
PARTS = ("nothing", "hair", "skin", "clothes", "worn")


def parts(picture):
    """How much each pixel of a picture is nothing, hair, skin, clothes, or something else that is worn (a helmet, glasses, an earring): MediaPipe's
    `selfie_multiclass_256x256`, Apache 2.0, a third of a second on a processor."""
    import mediapipe as mp

    r = _parted().segment(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(picture)))
    none, hair, body, face, clothes, worn = (m.numpy_view().squeeze() for m in r.confidence_masks)
    return np.stack([none, hair, body + face, clothes, worn], -1)


class Parted:
    """What each place of a figure is, by `parts` of pictures of it from all sides: `views` are `(middle, metres across, degrees round, how much its
    word counts)`."""

    def __init__(self, meshes, views, size=1000):
        self.views = []
        for middle, wide, turn, much in views:
            v = View(meshes, middle, wide, size=size, turn=turn, light=.35)
            self.views.append((v, parts(v.picture).astype(np.float32), much))

    def __call__(self, X, N):
        """For places `X` with normals `N`; what no picture shows is what is next to it."""
        out, sure = np.zeros((len(X), len(PARTS))), np.zeros(len(X))
        for v, p, much in self.views:
            px = v.pixels(X)
            i, j = (np.clip(px[:, k].astype(int), 0, v.size - 1) for k in (0, 1))
            w = np.where((px[:, :2] > 0).all(1) & (px[:, :2] < v.size).all(1) & (px[:, 2] < v.depth[j * v.size + i] + 3 / v.k), much * np.clip(-(N @ v.R.T)[:, 1], 0, 1) ** 2, 0)
            out += w[:, None] * p[j, i]
            sure += w
        out /= np.maximum(sure, 1e-9)[:, None]
        dark = sure < .02
        if dark.any() and not dark.all():
            on = np.nonzero(~dark)[0][::7]
            out[dark] = out[on[cKDTree(X[on]).query(X[dark], workers=8)[1]]]
        return out


def outside(P, T, extra=(), size=400, ways=26):
    """Which points can be seen from somewhere: not the inside of a mouth, a sleeve, a skull. `extra`: `(P, T)` of what hides besides."""
    g = np.array([(x, y, z) for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (-1, 0, 1) if (x, y, z) != (0, 0, 0)], float)[:ways]
    Q, F, n = [P], [T], len(P)
    for p, t in extra:
        Q.append(p), F.append(t + n)
        n += len(p)
    Q, F = np.concatenate(Q), np.concatenate(F)
    N, mid, wide = normals(P, T), (P.max(0) + P.min(0)) / 2, float(np.linalg.norm(np.ptp(P, axis=0))) * 1.02
    seen = np.zeros(len(P), bool)
    for d in g:
        d = d / np.linalg.norm(d)
        x = np.cross((0, 0, 1) if abs(d[2]) < .9 else (0, 1, 0), d)
        x /= np.linalg.norm(x)
        y = np.cross(d, x)
        S = np.stack([(Q - mid) @ x * size / wide + size / 2, (Q - mid) @ y * size / wide + size / 2, -(Q - mid) @ d + 1000.0], 1)
        t, at, share = _pieces(S, F, size, size)
        z = np.full(size * size, np.inf)
        np.minimum.at(z, at, (S[F[t], 2] * share).sum(1))
        i, j = (np.clip(S[:len(P), k].astype(int), 0, size - 1) for k in (0, 1))
        near = z[j * size + i]
        seen |= (S[:len(P), 2] <= near + 2.5 * wide / size) & (N @ d > .15)
    return seen
