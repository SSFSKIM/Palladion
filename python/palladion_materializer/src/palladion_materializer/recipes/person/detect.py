"""Where a face is in a picture: MediaPipe's landmark models (Google, Apache-2.0), run by LiteRT alone, which is
a twentieth of what the program around them weighs. A picture is an array (height, width, 3) of 8 bits; a mark is its
column, its row and how near it is, in points of that picture."""

from __future__ import annotations

import functools
import hashlib
import io
import urllib.request
import zipfile
from importlib.metadata import PackageNotFoundError, version
from typing import NamedTuple

import numpy as np

from .. import NotMade

_AT = "https://storage.googleapis.com/mediapipe-models/"


class File(NamedTuple):
    url: str
    size: int
    sha256: str


FILES = {
    "face": File(_AT + "face_landmarker/face_landmarker/float16/1/face_landmarker.task", 3758596,
                 "64184e229b263107bc2b804c6625db1341ff2bb731874b0bcc2fe6544e0bc9ff"),
    "stuffs": File(_AT + "image_segmenter/selfie_multiclass_256x256/float32/1/selfie_multiclass_256x256.tflite", 16371837,
                   "c6748b1253a99067ef71f7e26ca71096cd449baefa8f101900ea23016507e0e0"),
}


def file(name: str) -> bytes:
    """A file of the models, fetched once into the blob store, where it lies by its hash as all else does."""
    from ...blobstore.local import BlobStore

    its, store = FILES[name], BlobStore.default()
    blob = f"sha256:{its.sha256}"
    if store.has(blob):
        return store.get(blob).read_bytes()
    try:
        with urllib.request.urlopen(its.url, timeout=120) as reply:
            data = reply.read(its.size + 1)
    except OSError as e:
        raise NotMade(f"the detector of a {name} can't be fetched ({its.url}): {e}") from None
    if hashlib.sha256(data).hexdigest() != its.sha256:
        raise NotMade(f"the detector of a {name} at {its.url} is another file than it was")
    store.put_bytes(data)
    return data


#: LiteRT has no package for an older Python (pyproject.toml).
_LACKS = "a person is made with Python 3.11 or later, where the package ai-edge-litert is"


def reader() -> dict[str, str]:
    """What runs the models, for a recipe's ``tools``."""
    try:
        return {"ai-edge-litert": version("ai-edge-litert")}
    except PackageNotFoundError:
        raise NotMade(_LACKS) from None


class _Net:
    def __init__(self, data: bytes):
        try:
            from ai_edge_litert.interpreter import Interpreter
        except ImportError:
            raise NotMade(_LACKS) from None
        self.net = Interpreter(model_content=data, num_threads=4)
        self.net.allocate_tensors()
        self.into = self.net.get_input_details()[0]
        self.size = int(self.into["shape"][1])
        self.out = self.net.get_output_details()

    def __call__(self, picture: np.ndarray) -> list[np.ndarray]:
        self.net.set_tensor(self.into["index"], picture[None].astype(np.float32))
        self.net.invoke()
        return [self.net.get_tensor(o["index"])[0] for o in self.out]


@functools.cache
def _nets(name: str) -> dict[str, _Net]:
    with zipfile.ZipFile(io.BytesIO(file(name))) as z:
        return {n: _Net(z.read(n)) for n in z.namelist() if n.endswith("detector.tflite")}


@functools.cache
def _stuffs() -> _Net:
    return _Net(file("stuffs"))


def stuffs(picture: np.ndarray, middle, side: float) -> tuple[np.ndarray, np.ndarray]:
    """How surely each point of a square of a picture is nothing, hair, skin of a body, that of a face, clothes, or something else that is worn, (256, 256, 6);
    and what takes its points to the picture's."""
    net = _stuffs()
    small, back = _cut(picture, middle, side, 0.0, net.size, "nearest")
    q = net(small)[0]
    q = np.exp(q - q.max(-1, keepdims=True))
    return q / q.sum(-1, keepdims=True), back


def _cut(picture: np.ndarray, middle, side: float, turn: float, size: int, past: str = "constant") -> tuple[np.ndarray, np.ndarray]:
    """A square of the picture, turned, as ``size`` points a side from 0 to 1; and what takes its points back to the picture's."""
    from scipy.ndimage import gaussian_filter, map_coordinates

    c, s = np.cos(turn), np.sin(turn)
    k = side / size
    back = np.array([[c * k, -s * k, 0], [s * k, c * k, 0]])
    back[:, 2] = np.asarray(middle) - back[:, :2] @ [size / 2, size / 2]
    im = picture.astype(np.float32) / 255
    if k > 1.5:  # nothing between the points that are looked up is passed over
        im = gaussian_filter(im, (.4 * k, .4 * k, 0))
    y, x = np.mgrid[:size, :size] + 0.5
    at = back[:, :2] @ np.stack([x.ravel(), y.ravel()]) + back[:, 2:]
    out = np.stack([map_coordinates(im[..., i], [at[1] - .5, at[0] - .5], order=1, mode=past) for i in range(3)], 1)
    return out.reshape(size, size, 3), back


def _back(marks: np.ndarray, back: np.ndarray, size: int) -> np.ndarray:
    k = np.hypot(back[0, 0], back[1, 0])
    return np.concatenate([marks[:, :2] @ back[:, :2].T + back[:, 2], marks[:, 2:3] * k], 1)


@functools.cache
def _anchors() -> np.ndarray:
    grid = lambda n, k: np.repeat(np.stack(np.meshgrid(np.arange(n) + .5, np.arange(n) + .5), -1).reshape(-1, 2) / n, k, 0)  # noqa: E731
    return np.concatenate([grid(16, 2), grid(8, 6)])


def faces(picture: np.ndarray, least: float = 0.3, part: tuple | None = None) -> list[tuple[float, np.ndarray, float, float]]:
    """The faces in a picture, the surest first: how sure, the middle, the side of the square about it, how it is turned. ``part``: the middle and side of
    a square that is looked at alone, for the detector misses faces much smaller than a tenth of what it sees."""
    net = _nets("face")["face_detector.tflite"]
    high, wide = picture.shape[:2]
    middle, side = part or ((wide / 2, high / 2), max(high, wide))
    small, back = _cut(picture, middle, side, 0.0, net.size)
    a, b = net(small * 2 - 1)
    boxes, sure = (a, b) if a.shape[-1] == 16 else (b, a)
    sure = 1 / (1 + np.exp(-np.clip(sure[:, 0], -80, 80)))
    out = []
    for i in np.argsort(-sure):
        if sure[i] < least or len(out) == 4:
            break
        at = boxes[i].reshape(-1, 2) / net.size
        at[[0, *range(2, 8)]] += _anchors()[i]
        at = at * net.size @ back[:, :2].T
        at[[0, *range(2, 8)]] += back[:, 2]
        eyes = at[3] - at[2]
        if all(np.linalg.norm(at[0] - m) > .5 * s for _, m, s, _ in out):
            out.append((float(sure[i]), at[0], 1.5 * float(np.abs(at[1]).max()), float(np.arctan2(eyes[1], eyes[0]))))
    return out


def _parts(high: int, wide: int):
    """The whole picture, then squares of it, smaller and smaller, the upper ones first."""
    yield None
    for share in (.5, .28):
        side = share * max(high, wide)
        rows, columns = (np.linspace(side / 2, v - side / 2, max(int(np.ceil(2 * v / side)) - 1, 1)) if v > side else [v / 2] for v in (high, wide))
        yield from (((x, y), side) for y in rows for x in columns)


def face(picture: np.ndarray, near: tuple | None = None, least: float = 0.5) -> np.ndarray | None:
    """The 478 marks of a face: that in the square ``near`` (its middle, side and turn), or the surest one there is."""
    net = _nets("face")["face_landmarks_detector.tflite"]
    best = None
    for where in ((near,) if near is not None else (f[1:] for part in _parts(*picture.shape[:2]) for f in faces(picture, .15 if part is None else .4, part)[:2])):
        for _ in range(3):
            small, back = _cut(picture, *where, net.size)
            out = net(small)
            marks = next(o for o in out if o.size == 478 * 3).reshape(-1, 3)
            sure = 1 / (1 + float(np.exp(-next(o for o in out if o.shape == (1, 1, 1)).ravel()[0])))
            marks = _back(marks, back, net.size)
            eyes = marks[263, :2] - marks[33, :2]
            turn = float(np.arctan2(eyes[1], eyes[0]))
            level = marks[:, :2] @ np.array([[np.cos(turn), -np.sin(turn)], [np.sin(turn), np.cos(turn)]])
            low, high = level.min(0), level.max(0)
            middle = np.array([[np.cos(turn), -np.sin(turn)], [np.sin(turn), np.cos(turn)]]) @ ((low + high) / 2)
            where = middle, 1.5 * float((high - low).max()), turn
        if best is None or sure > best[0]:
            best = sure, marks
        if best[0] > .8:
            break
    return best[1] if best is not None and best[0] >= least else None
